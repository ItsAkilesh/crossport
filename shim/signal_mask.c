/*
 * File: shim/signal_mask.c
 * Purpose: Signal masks and pending signals, sigprocmask, pthread_sigmask, sigpending, sigsuspend, pause, sigwait and sigtimedwait
 * Author: Akilesh
 * Date: 2026-12-04
 *
 * A mask is 64 bits (one per signal). The main thread's lives in a variable that helper threads also reach, because a signal from a
 * timer or another process is handled as if the main thread received it. Other threads keep their mask in a thread cell. A blocked
 * signal is recorded as pending (it does not queue: one bit per signal) and is delivered when the mask releases it, inside the call
 * that released it, as Linux does. sigwait and sigtimedwait take pending signals without running their handlers.
 */

#include <string.h>

#include "signal_block.h"
#include "signal_mask.h"
#include "thread_cell.h"

#define SIG_BLOCK_HOW 0
#define SIG_UNBLOCK_HOW 1
#define SIG_SETMASK_HOW 2
#define SIGSET_BYTES 128
#define SIGINFO_BYTES 128
#define MILLISECONDS_PER_SECOND 1000
#define NANOSECONDS_PER_MILLISECOND 1000000
#define UNBLOCKABLE (shim_signal_bit(SIGNAL_KILL) | shim_signal_bit(SIGNAL_STOP))

static volatile LONG64 g_main_mask;
static volatile LONG64 g_pending;
static ThreadCell g_thread_mask = THREAD_CELL_INIT;
static HANDLE g_pending_event;
static INIT_ONCE g_event_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK make_event(PINIT_ONCE once, PVOID parameter, PVOID *context)
{
    (void)once;
    (void)parameter;
    (void)context;
    g_pending_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    return TRUE;
}

static int uses_main_mask(int for_process)
{
    return for_process || shim_block_is_main_thread();
}

static uint64_t load_mask(int for_process)
{
    if (uses_main_mask(for_process)) {
        return (uint64_t)g_main_mask;
    }
    return (uint64_t)(uintptr_t)thread_cell_get(&g_thread_mask);
}

static void store_mask(uint64_t mask, int for_process)
{
    if (uses_main_mask(for_process)) {
        InterlockedExchange64(&g_main_mask, (LONG64)mask);
    } else {
        thread_cell_set(&g_thread_mask, (void *)(uintptr_t)mask);
    }
}

int shim_mask_is_blocked(int signal_number, int for_process)
{
    return (load_mask(for_process) & shim_signal_bit(signal_number)) != 0;
}

void shim_mask_set_pending(int signal_number)
{
    InitOnceExecuteOnce(&g_event_once, make_event, NULL, NULL);
    InterlockedOr64(&g_pending, (LONG64)shim_signal_bit(signal_number));
    SetEvent(g_pending_event);
}

uint64_t shim_mask_enter(uint64_t bits, int for_process)
{
    uint64_t before = load_mask(for_process);
    store_mask(before | bits, for_process);
    return bits & ~before;
}

void shim_mask_leave(uint64_t added, int for_process)
{
    store_mask(load_mask(for_process) & ~added, for_process);
}

static int lowest_deliverable(int for_process)
{
    uint64_t ready = (uint64_t)g_pending & ~load_mask(for_process);
    for (int number = 1; number <= SIGNAL_MAX && ready != 0; number++) {
        if (ready & shim_signal_bit(number)) {
            return number;
        }
    }
    return 0;
}

int shim_mask_flush_pending(int for_process)
{
    int number;
    int count = 0;
    while ((number = lowest_deliverable(for_process)) != 0) {
        InterlockedAnd64(&g_pending, (LONG64)~shim_signal_bit(number));
        shim_signal_perform(number, for_process);
        count++;
    }
    return count;
}

void shim_mask_reset_after_fork(void)
{
    InterlockedExchange64(&g_pending, 0);
    if (g_pending_event != NULL) {
        ResetEvent(g_pending_event);
    }
}

static uint64_t set_to_bits(const void *set)
{
    uint64_t bits = 0;
    memcpy(&bits, set, sizeof(bits));
    return bits;
}

static void bits_to_set(uint64_t bits, void *set)
{
    ZeroMemory(set, SIGSET_BYTES);
    memcpy(set, &bits, sizeof(bits));
}

/* Returns 0 or an error number. */
static int change_mask(int how, const void *set, void *old)
{
    uint64_t before = load_mask(0);
    if (old != NULL) {
        bits_to_set(before, old);
    }
    if (set == NULL) {
        return 0;
    }
    uint64_t wanted = set_to_bits(set) & ~UNBLOCKABLE;
    if (how == SIG_BLOCK_HOW) {
        wanted |= before;
    } else if (how == SIG_UNBLOCK_HOW) {
        wanted = before & ~wanted;
    } else if (how != SIG_SETMASK_HOW) {
        return LINUX_EINVAL;
    }
    store_mask(wanted, 0);
    shim_mask_flush_pending(0);
    return 0;
}

LIBC_FN int sysv_sigprocmask(int how, const void *set, void *old)
{
    int error = change_mask(how, set, old);
    return error == 0 ? 0 : shim_fail(error);
}

/* Returns the error number, not -1. */
LIBC_FN int sysv_pthread_sigmask(int how, const void *set, void *old)
{
    return change_mask(how, set, old);
}

LIBC_FN int sysv_sigpending(void *set)
{
    bits_to_set((uint64_t)g_pending & load_mask(0), set);
    return 0;
}

LIBC_FN int sysv_sigsetmask(int mask)
{
    uint64_t before = load_mask(0);
    store_mask(((uint64_t)(uint32_t)mask) & ~UNBLOCKABLE, 0);
    shim_mask_flush_pending(0);
    return (int)(uint32_t)before;
}

/* Waits with `mask` in place until a handler has run, then restores the old mask and fails with EINTR. */
static int wait_for_handler(uint64_t mask)
{
    uint64_t before = load_mask(0);
    shim_block_begin(BLOCK_NEVER_RESTART);
    store_mask(mask & ~UNBLOCKABLE, 0);
    int ran = shim_mask_flush_pending(0);
    HANDLE event = shim_block_event();
    if (ran == 0 && event != NULL && !shim_block_is_interrupted()) {
        WaitForSingleObject(event, INFINITE);
    }
    shim_block_end();
    store_mask(before, 0);
    return shim_fail(LINUX_EINTR);
}

LIBC_FN int sysv_sigsuspend(const void *mask)
{
    return wait_for_handler(set_to_bits(mask));
}

LIBC_FN int sysv_pause(void)
{
    return wait_for_handler(load_mask(0));
}

static int take_pending(uint64_t wanted)
{
    uint64_t ready = (uint64_t)g_pending & wanted;
    for (int number = 1; number <= SIGNAL_MAX && ready != 0; number++) {
        LONG64 bit = (LONG64)shim_signal_bit(number);
        if ((ready & shim_signal_bit(number)) && (InterlockedAnd64(&g_pending, ~bit) & bit) != 0) {
            return number;
        }
    }
    return 0;
}

/* Returns the signal taken, or 0 on timeout (a timeout below zero waits forever). */
static int wait_for_pending(uint64_t wanted, int64_t timeout_ms)
{
    InitOnceExecuteOnce(&g_event_once, make_event, NULL, NULL);
    ULONGLONG start = GetTickCount64();
    for (;;) {
        ResetEvent(g_pending_event);
        int number = take_pending(wanted);
        int64_t elapsed = (int64_t)(GetTickCount64() - start);
        if (number != 0 || (timeout_ms >= 0 && elapsed >= timeout_ms)) {
            return number;
        }
        WaitForSingleObject(g_pending_event, timeout_ms < 0 ? INFINITE : (DWORD)(timeout_ms - elapsed));
    }
}

LIBC_FN int sysv_sigwait(const void *set, int *signal_number)
{
    *signal_number = wait_for_pending(set_to_bits(set), -1);
    return 0;
}

/* siginfo_t starts with si_signo; the rest is left zero. */
static int wait_for_info(const void *set, void *info, int64_t timeout_ms)
{
    int number = wait_for_pending(set_to_bits(set), timeout_ms);
    if (number == 0) {
        return shim_fail(LINUX_EAGAIN);
    }
    if (info != NULL) {
        ZeroMemory(info, SIGINFO_BYTES);
        *(int *)info = number;
    }
    return number;
}

LIBC_FN int sysv_sigwaitinfo(const void *set, void *info)
{
    return wait_for_info(set, info, -1);
}

LIBC_FN int sysv_sigtimedwait(const void *set, void *info, const int64_t *timeout)
{
    int64_t milliseconds = timeout == NULL ? -1 : timeout[0] * MILLISECONDS_PER_SECOND + (timeout[1] + NANOSECONDS_PER_MILLISECOND - 1) / NANOSECONDS_PER_MILLISECOND;
    return wait_for_info(set, info, milliseconds);
}
