/*
 * File: shim/posix_timers.c
 * Purpose: POSIX per-process timers: timer_create, timer_settime, timer_gettime, timer_getoverrun and timer_delete
 * Author: Akilesh
 * Date: 2026-12-01
 *
 * Each timer owns one helper thread created through the shim's pthread_create, so it has the thread-local state guest code needs
 * (stack-protector canary, errno). The thread waits on a high-resolution waitable timer and a stop event. Expiry is computed on the
 * monotonic clock from a stored deadline, so interval timers do not drift and the overrun count is exact:
 *   SIGEV_SIGNAL / SIGEV_THREAD_ID: the registered handler runs on the timer's helper thread (not on the thread that armed it),
 *     the same limitation as alarm (signal.c); a handler that reads per-thread state sees the helper's instead of the target's.
 *     The default action of the signal ends the process, as it does for alarm.
 *   SIGEV_THREAD: the notify function runs on a new detached thread for every expiry, as glibc does; sigev_notify_attributes is ignored.
 *   SIGEV_NONE: only timer_gettime and timer_getoverrun observe the timer.
 * Supported clocks: CLOCK_REALTIME, CLOCK_MONOTONIC, CLOCK_MONOTONIC_RAW, the coarse clocks and CLOCK_BOOTTIME. Absolute CLOCK_REALTIME
 * expiries are converted to the monotonic clock when armed, so a later wall-clock change does not move them. The CPU-time clocks are refused.
 */

#include "libc_abi.h"

#define CLOCK_REALTIME_ID 0
#define CLOCK_MONOTONIC_ID 1
#define CLOCK_MONOTONIC_RAW_ID 4
#define CLOCK_REALTIME_COARSE_ID 5
#define CLOCK_MONOTONIC_COARSE_ID 6
#define CLOCK_BOOTTIME_ID 7
#define TIMER_ABSTIME_FLAG 1
#define SIGEV_SIGNAL_KIND 0
#define SIGEV_NONE_KIND 1
#define SIGEV_THREAD_KIND 2
#define SIGEV_THREAD_ID_KIND 4
#define SIGNAL_ALARM 14
#define SIGNAL_LAST 64
#define NANOSECONDS_PER_SECOND 1000000000ll
#define NANOSECONDS_PER_TICK 100ll
#define UNIX_EPOCH_TICKS 116444736000000000ll
#define TIMER_LIMIT 256
#define TIMER_MAGIC 0x504F5458u
#define ATTR_WORDS 7
#define ATTR_DETACHED_FLAG 1u
#define OVERRUN_MAX 2147483647
#define NS_FAR_FUTURE (INT64_MAX / 4)

typedef struct {
    int64_t seconds;
    int64_t nanoseconds;
} TimeSpec;

typedef struct {
    TimeSpec interval;
    TimeSpec value;
} ITimerSpec;

typedef void (SYSV *NotifyFunction)(uint64_t);

/* Linux struct sigevent on x86-64. */
typedef struct {
    uint64_t value;
    int signal_number;
    int notify;
    NotifyFunction function;
    void *attributes;
} SigEvent;

typedef struct {
    uint32_t magic;
    int notify;
    int signal_number;
    int clock;
    uint64_t value;
    NotifyFunction function;
    HANDLE waitable;
    HANDLE stop;
    uint64_t thread;
    volatile DWORD thread_id;
    int is_armed;
    int is_self_owned;
    int64_t deadline_ns;
    int64_t interval_ns;
    int overrun;
} PosixTimer;

typedef struct {
    NotifyFunction function;
    uint64_t value;
} Notification;

typedef void *(SYSV *ThreadStart)(void *);

int SYSV pthread_create(uint64_t *out, const void *attr, ThreadStart start, void *argument);
int SYSV pthread_join(uint64_t id, void **result);
int SYSV pthread_detach(uint64_t id);
void shim_deliver_timer_signal(int signal_number);

static SRWLOCK g_lock = SRWLOCK_INIT;
static PosixTimer *g_timers[TIMER_LIMIT];
static LARGE_INTEGER g_frequency;

static int64_t monotonic_ns(void)
{
    LARGE_INTEGER now;
    if (g_frequency.QuadPart == 0) {
        QueryPerformanceFrequency(&g_frequency);
    }
    QueryPerformanceCounter(&now);
    int64_t whole = now.QuadPart / g_frequency.QuadPart;
    int64_t part = now.QuadPart % g_frequency.QuadPart;
    return whole * NANOSECONDS_PER_SECOND + part * NANOSECONDS_PER_SECOND / g_frequency.QuadPart;
}

static int64_t realtime_ns(void)
{
    FILETIME file;
    GetSystemTimePreciseAsFileTime(&file);
    uint64_t ticks = ((uint64_t)file.dwHighDateTime << 32) | file.dwLowDateTime;
    return ((int64_t)ticks - UNIX_EPOCH_TICKS) * NANOSECONDS_PER_TICK;
}

static int is_supported_clock(int clock)
{
    return clock == CLOCK_REALTIME_ID || clock == CLOCK_MONOTONIC_ID || clock == CLOCK_MONOTONIC_RAW_ID ||
           clock == CLOCK_REALTIME_COARSE_ID || clock == CLOCK_MONOTONIC_COARSE_ID || clock == CLOCK_BOOTTIME_ID;
}

static int is_realtime_clock(int clock)
{
    return clock == CLOCK_REALTIME_ID || clock == CLOCK_REALTIME_COARSE_ID;
}

static int is_valid_spec(const TimeSpec *spec)
{
    return spec->seconds >= 0 && spec->nanoseconds >= 0 && spec->nanoseconds < NANOSECONDS_PER_SECOND;
}

static int64_t spec_to_ns(const TimeSpec *spec)
{
    if (spec->seconds > NS_FAR_FUTURE / NANOSECONDS_PER_SECOND) {
        return NS_FAR_FUTURE;
    }
    return spec->seconds * NANOSECONDS_PER_SECOND + spec->nanoseconds;
}

static void ns_to_spec(TimeSpec *out, int64_t nanoseconds)
{
    out->seconds = nanoseconds / NANOSECONDS_PER_SECOND;
    out->nanoseconds = nanoseconds % NANOSECONDS_PER_SECOND;
}

/* Finds a live timer by the handle the program holds. Caller holds the lock. */
static PosixTimer *find_timer(const void *handle)
{
    for (int index = 0; index < TIMER_LIMIT; index++) {
        if (handle != NULL && g_timers[index] == handle) {
            return g_timers[index];
        }
    }
    return NULL;
}

static void unregister_timer(const PosixTimer *timer)
{
    for (int index = 0; index < TIMER_LIMIT; index++) {
        if (g_timers[index] == timer) {
            g_timers[index] = NULL;
        }
    }
}

/* Starts the waitable timer for a deadline on the monotonic clock. Caller holds the lock. */
static void schedule(PosixTimer *timer)
{
    int64_t remaining = timer->deadline_ns - monotonic_ns();
    LARGE_INTEGER due;
    due.QuadPart = remaining > 0 ? -(remaining / NANOSECONDS_PER_TICK) - 1 : -1;
    SetWaitableTimer(timer->waitable, &due, 0, NULL, NULL, FALSE);
}

static void *SYSV notify_main(void *argument)
{
    Notification note = *(Notification *)argument;
    HeapFree(GetProcessHeap(), 0, argument);
    note.function(note.value);
    return NULL;
}

static void start_notify_thread(const PosixTimer *timer)
{
    Notification *note = (Notification *)HeapAlloc(GetProcessHeap(), 0, sizeof(*note));
    if (note == NULL) {
        return;
    }
    note->function = timer->function;
    note->value = timer->value;
    uint64_t detached[ATTR_WORDS] = {ATTR_DETACHED_FLAG, 0, 0, 0, 0, 0, 0};
    uint64_t thread;
    if (pthread_create(&thread, detached, notify_main, note) != 0) {
        HeapFree(GetProcessHeap(), 0, note);
    }
}

static void free_timer(PosixTimer *timer)
{
    CloseHandle(timer->waitable);
    CloseHandle(timer->stop);
    timer->magic = 0;
    HeapFree(GetProcessHeap(), 0, timer);
}

/* Moves the deadline past now and records how many expirations were missed. Caller holds the lock. */
static void take_expirations(PosixTimer *timer, int64_t now)
{
    int64_t missed = 0;
    if (timer->interval_ns > 0) {
        missed = (now - timer->deadline_ns) / timer->interval_ns;
        timer->deadline_ns += (missed + 1) * timer->interval_ns;
        schedule(timer);
    } else {
        timer->is_armed = 0;
    }
    timer->overrun = missed > OVERRUN_MAX ? OVERRUN_MAX : (int)missed;
}

static void fire(const PosixTimer *timer)
{
    if (timer->notify == SIGEV_THREAD_KIND) {
        start_notify_thread(timer);
    } else if (timer->notify != SIGEV_NONE_KIND) {
        shim_deliver_timer_signal(timer->signal_number);
    }
}

/* The helper thread: waits for the deadline, fires, and exits when the stop event is set. */
static void *SYSV timer_main(void *argument)
{
    PosixTimer *timer = (PosixTimer *)argument;
    HANDLE waits[2] = {timer->stop, timer->waitable};
    timer->thread_id = GetCurrentThreadId();
    while (WaitForMultipleObjects(2, waits, FALSE, INFINITE) == WAIT_OBJECT_0 + 1) {
        AcquireSRWLockExclusive(&g_lock);
        int64_t now = monotonic_ns();
        int is_due = timer->is_armed && now >= timer->deadline_ns;
        if (is_due) {
            take_expirations(timer, now);
        } else if (timer->is_armed) {
            schedule(timer);
        }
        ReleaseSRWLockExclusive(&g_lock);
        if (is_due) {
            fire(timer);
        }
    }
    if (timer->is_self_owned) {
        free_timer(timer);
    }
    return NULL;
}

static int is_valid_event(const SigEvent *event)
{
    if (event->notify == SIGEV_NONE_KIND) {
        return 1;
    }
    if (event->notify == SIGEV_SIGNAL_KIND || event->notify == SIGEV_THREAD_ID_KIND) {
        return event->signal_number > 0 && event->signal_number <= SIGNAL_LAST;
    }
    return event->notify == SIGEV_THREAD_KIND && event->function != NULL;
}

static HANDLE make_waitable(void)
{
    HANDLE handle = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    return handle != NULL ? handle : CreateWaitableTimerW(NULL, FALSE, NULL);
}

static PosixTimer *new_timer(int clock, const SigEvent *event)
{
    PosixTimer *timer = (PosixTimer *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*timer));
    if (timer == NULL) {
        return NULL;
    }
    timer->magic = TIMER_MAGIC;
    timer->clock = clock;
    timer->notify = event != NULL ? event->notify : SIGEV_SIGNAL_KIND;
    timer->signal_number = event != NULL ? event->signal_number : SIGNAL_ALARM;
    timer->value = event != NULL ? event->value : (uint64_t)(uintptr_t)timer;
    timer->function = event != NULL ? event->function : NULL;
    timer->waitable = make_waitable();
    timer->stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (timer->waitable == NULL || timer->stop == NULL) {
        if (timer->waitable != NULL) {
            CloseHandle(timer->waitable);
        }
        if (timer->stop != NULL) {
            CloseHandle(timer->stop);
        }
        HeapFree(GetProcessHeap(), 0, timer);
        return NULL;
    }
    return timer;
}

static int register_timer(PosixTimer *timer)
{
    for (int index = 0; index < TIMER_LIMIT; index++) {
        if (g_timers[index] == NULL) {
            g_timers[index] = timer;
            return 1;
        }
    }
    return 0;
}

LIBC_FN int sysv_timer_create(int clock, const SigEvent *event, void **out)
{
    if (!is_supported_clock(clock) || (event != NULL && !is_valid_event(event))) {
        return shim_fail(LINUX_EINVAL);
    }
    if (out == NULL) {
        return shim_fail(LINUX_EFAULT);
    }
    PosixTimer *timer = new_timer(clock, event);
    if (timer == NULL) {
        return shim_fail(LINUX_ENOMEM);
    }
    AcquireSRWLockExclusive(&g_lock);
    int is_registered = register_timer(timer);
    ReleaseSRWLockExclusive(&g_lock);
    if (!is_registered || pthread_create(&timer->thread, NULL, timer_main, timer) != 0) {
        AcquireSRWLockExclusive(&g_lock);
        unregister_timer(timer);
        ReleaseSRWLockExclusive(&g_lock);
        free_timer(timer);
        return shim_fail(LINUX_EAGAIN);
    }
    *out = timer;
    return 0;
}

/* Caller holds the lock. */
static void fill_current(const PosixTimer *timer, ITimerSpec *out)
{
    int64_t remaining = timer->is_armed ? timer->deadline_ns - monotonic_ns() : 0;
    if (timer->is_armed && remaining <= 0) {
        remaining = 1;
    }
    ns_to_spec(&out->value, remaining);
    ns_to_spec(&out->interval, timer->interval_ns);
}

/* Converts an absolute expiry on the timer's clock to a deadline on the monotonic clock. */
static int64_t absolute_deadline(const PosixTimer *timer, int64_t wanted_ns)
{
    int64_t now_on_clock = is_realtime_clock(timer->clock) ? realtime_ns() : monotonic_ns();
    return monotonic_ns() + (wanted_ns - now_on_clock);
}

LIBC_FN int sysv_timer_settime(void *handle, int flags, const ITimerSpec *wanted, ITimerSpec *previous)
{
    if (wanted == NULL) {
        return shim_fail(LINUX_EFAULT);
    }
    AcquireSRWLockExclusive(&g_lock);
    PosixTimer *timer = find_timer(handle);
    if (timer == NULL || !is_valid_spec(&wanted->value) || !is_valid_spec(&wanted->interval)) {
        ReleaseSRWLockExclusive(&g_lock);
        return shim_fail(LINUX_EINVAL);
    }
    if (previous != NULL) {
        fill_current(timer, previous);
    }
    int64_t value_ns = spec_to_ns(&wanted->value);
    timer->interval_ns = spec_to_ns(&wanted->interval);
    timer->overrun = 0;
    if (value_ns == 0) {
        timer->is_armed = 0;
        timer->interval_ns = 0;
        CancelWaitableTimer(timer->waitable);
    } else {
        timer->is_armed = 1;
        timer->deadline_ns = (flags & TIMER_ABSTIME_FLAG) ? absolute_deadline(timer, value_ns) : monotonic_ns() + value_ns;
        schedule(timer);
    }
    ReleaseSRWLockExclusive(&g_lock);
    return 0;
}

LIBC_FN int sysv_timer_gettime(void *handle, ITimerSpec *current)
{
    if (current == NULL) {
        return shim_fail(LINUX_EFAULT);
    }
    AcquireSRWLockShared(&g_lock);
    PosixTimer *timer = find_timer(handle);
    if (timer != NULL) {
        fill_current(timer, current);
    }
    ReleaseSRWLockShared(&g_lock);
    return timer != NULL ? 0 : shim_fail(LINUX_EINVAL);
}

LIBC_FN int sysv_timer_getoverrun(void *handle)
{
    AcquireSRWLockShared(&g_lock);
    PosixTimer *timer = find_timer(handle);
    int overrun = timer != NULL ? timer->overrun : -1;
    ReleaseSRWLockShared(&g_lock);
    return overrun >= 0 ? overrun : shim_fail(LINUX_EINVAL);
}

/* Deleting from the timer's own handler cannot join the helper thread, so the helper frees the timer when its handler returns. */
LIBC_FN int sysv_timer_delete(void *handle)
{
    AcquireSRWLockExclusive(&g_lock);
    PosixTimer *timer = find_timer(handle);
    if (timer != NULL) {
        unregister_timer(timer);
        timer->is_armed = 0;
        timer->is_self_owned = GetCurrentThreadId() == timer->thread_id;
        CancelWaitableTimer(timer->waitable);
        SetEvent(timer->stop);
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (timer == NULL) {
        return shim_fail(LINUX_EINVAL);
    }
    if (timer->is_self_owned) {
        pthread_detach(timer->thread);
        return 0;
    }
    pthread_join(timer->thread, NULL);
    free_timer(timer);
    return 0;
}
