/*
 * File: shim/libc_sweep4.c
 * Purpose: The wide number conversions (wcstol and friends, wcstod, the glibc 2.38 __isoc23 names), case-blind wide comparison, the fortified wide
 *          copies, POSIX barriers, preadv, pwritev and their 64 forms, device number macros, message catalogs, execle, brk and small stubs
 * Author: Akilesh
 * Date: 2026-11-29
 *
 * Found by the fourth application sweep (fish, tcsh, ksh, tclsh, cmake, bsdtar, dig, php and ruby each failed on a few of these).
 */

#include <string.h>

#include "libc_abi.h"
#include "startinfo.h"
#include "stdio_internal.h"

#define NARROW_PREFIX_CHARS 1024
#define BARRIER_SERIAL_THREAD (-1)
#define DEV_MINOR_MASK 0xffu
#define DEV_MAJOR_MASK 0xfffu

typedef int32_t Wide;

LIBC_FN int64_t sysv_strtol(const char *text, char **end, int base);
LIBC_FN int64_t sysv_strtoll(const char *text, char **end, int base);
LIBC_FN uint64_t sysv_strtoul(const char *text, char **end, int base);
LIBC_FN uint64_t sysv_strtoull(const char *text, char **end, int base);
LIBC_FN double sysv_strtod(const char *text, char **end);
LIBC_FN size_t sysv_wcslen(const Wide *text);
LIBC_FN Wide *sysv_wcscpy(Wide *destination, const Wide *source);
LIBC_FN Wide *sysv_wcscat(Wide *destination, const Wide *source);
LIBC_FN int sysv_vfwprintf(ShimFile *stream, const Wide *format, __builtin_sysv_va_list arguments);
LIBC_FN int64_t sysv_pread(int fd, void *buffer, size_t count, int64_t offset);
LIBC_FN int64_t sysv_pwrite(int fd, const void *buffer, size_t count, int64_t offset);
LIBC_FN int sysv_execve(const char *path, char *const arguments[], char *const environment[]);
LIBC_FN NORETURN void sysv___chk_fail(void);
LIBC_FN void *sysv_malloc(size_t size);
LIBC_FN void sysv_free(void *block);

/* Copies the leading ASCII characters of a wide string into `out` (a number never contains anything else) and returns how many. */
static size_t narrow_prefix(const Wide *text, char *out)
{
    size_t length = 0;
    while (length < NARROW_PREFIX_CHARS - 1 && text[length] > 0 && text[length] < 0x80) {
        out[length] = (char)text[length];
        length++;
    }
    out[length] = 0;
    return length;
}

/* Where parsing stopped, as a pointer into the wide string. */
static void set_end(Wide **end, const Wide *text, const char *narrow, const char *stopped)
{
    if (end != NULL) {
        *end = (Wide *)text + (stopped - narrow);
    }
}

LIBC_FN int64_t sysv_wcstol(const Wide *text, Wide **end, int base)
{
    char narrow[NARROW_PREFIX_CHARS];
    char *stopped;
    narrow_prefix(text, narrow);
    int64_t value = sysv_strtol(narrow, &stopped, base);
    set_end(end, text, narrow, stopped);
    return value;
}

LIBC_FN int64_t sysv_wcstoll(const Wide *text, Wide **end, int base)
{
    char narrow[NARROW_PREFIX_CHARS];
    char *stopped;
    narrow_prefix(text, narrow);
    int64_t value = sysv_strtoll(narrow, &stopped, base);
    set_end(end, text, narrow, stopped);
    return value;
}

LIBC_FN uint64_t sysv_wcstoul(const Wide *text, Wide **end, int base)
{
    char narrow[NARROW_PREFIX_CHARS];
    char *stopped;
    narrow_prefix(text, narrow);
    uint64_t value = sysv_strtoul(narrow, &stopped, base);
    set_end(end, text, narrow, stopped);
    return value;
}

LIBC_FN uint64_t sysv_wcstoull(const Wide *text, Wide **end, int base)
{
    char narrow[NARROW_PREFIX_CHARS];
    char *stopped;
    narrow_prefix(text, narrow);
    uint64_t value = sysv_strtoull(narrow, &stopped, base);
    set_end(end, text, narrow, stopped);
    return value;
}

LIBC_FN int64_t sysv_wcstoimax(const Wide *text, Wide **end, int base)
{
    return sysv_wcstoll(text, end, base);
}

LIBC_FN uint64_t sysv_wcstoumax(const Wide *text, Wide **end, int base)
{
    return sysv_wcstoull(text, end, base);
}

/* glibc 2.38 built with C23 headers calls these names for the same functions (binary prefixes like 0b are accepted in C23, which the narrow parsers also take). */
LIBC_FN int64_t sysv___isoc23_wcstol(const Wide *text, Wide **end, int base)
{
    return sysv_wcstol(text, end, base);
}

LIBC_FN int64_t sysv___isoc23_wcstoll(const Wide *text, Wide **end, int base)
{
    return sysv_wcstoll(text, end, base);
}

LIBC_FN uint64_t sysv___isoc23_wcstoul(const Wide *text, Wide **end, int base)
{
    return sysv_wcstoul(text, end, base);
}

LIBC_FN uint64_t sysv___isoc23_wcstoull(const Wide *text, Wide **end, int base)
{
    return sysv_wcstoull(text, end, base);
}

LIBC_FN int64_t sysv___isoc23_wcstoimax(const Wide *text, Wide **end, int base)
{
    return sysv_wcstoll(text, end, base);
}

LIBC_FN uint64_t sysv___isoc23_wcstoumax(const Wide *text, Wide **end, int base)
{
    return sysv_wcstoull(text, end, base);
}

LIBC_FN double sysv_wcstod(const Wide *text, Wide **end)
{
    char narrow[NARROW_PREFIX_CHARS];
    char *stopped;
    narrow_prefix(text, narrow);
    double value = sysv_strtod(narrow, &stopped);
    set_end(end, text, narrow, stopped);
    return value;
}

LIBC_FN double sysv_wcstod_l(const Wide *text, Wide **end, void *locale)
{
    (void)locale;
    return sysv_wcstod(text, end);
}

static Wide fold(Wide character)
{
    return character >= 'A' && character <= 'Z' ? character - 'A' + 'a' : character;
}

LIBC_FN int sysv_wcsncasecmp(const Wide *left, const Wide *right, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        Wide a = fold(left[i]);
        Wide b = fold(right[i]);
        if (a != b || a == 0) {
            return a < b ? -1 : (a > b ? 1 : 0);
        }
    }
    return 0;
}

LIBC_FN int sysv_wcscasecmp(const Wide *left, const Wide *right)
{
    return sysv_wcsncasecmp(left, right, (size_t)-1);
}

LIBC_FN Wide *sysv___wcscpy_chk(Wide *destination, const Wide *source, size_t destination_size)
{
    if (sysv_wcslen(source) + 1 > destination_size) {
        sysv___chk_fail();
    }
    return sysv_wcscpy(destination, source);
}

LIBC_FN Wide *sysv___wcscat_chk(Wide *destination, const Wide *source, size_t destination_size)
{
    if (sysv_wcslen(destination) + sysv_wcslen(source) + 1 > destination_size) {
        sysv___chk_fail();
    }
    return sysv_wcscat(destination, source);
}

LIBC_FN int sysv___vfwprintf_chk(ShimFile *stream, int flag, const Wide *format, __builtin_sysv_va_list arguments)
{
    (void)flag;
    return sysv_vfwprintf(stream, format, arguments);
}

LIBC_DATA(int, _nl_msg_cat_cntr);

/* pthread_barrier_t is 32 bytes; the first 28 hold a lock, a condition variable and three counters. */
typedef struct {
    SRWLOCK lock;
    CONDITION_VARIABLE changed;
    unsigned threshold;
    unsigned waiting;
    unsigned generation;
} Barrier;

_Static_assert(sizeof(Barrier) <= 32, "Barrier must fit in pthread_barrier_t");

LIBC_FN int sysv_pthread_barrier_init(Barrier *barrier, const void *attributes, unsigned count)
{
    (void)attributes;
    if (count == 0) {
        return LINUX_EINVAL;
    }
    InitializeSRWLock(&barrier->lock);
    InitializeConditionVariable(&barrier->changed);
    barrier->threshold = count;
    barrier->waiting = 0;
    barrier->generation = 0;
    return 0;
}

LIBC_FN int sysv_pthread_barrier_destroy(Barrier *barrier)
{
    (void)barrier;
    return 0;
}

/* The last thread to arrive wakes the others and gets PTHREAD_BARRIER_SERIAL_THREAD; the rest return 0. */
LIBC_FN int sysv_pthread_barrier_wait(Barrier *barrier)
{
    AcquireSRWLockExclusive(&barrier->lock);
    unsigned generation = barrier->generation;
    if (++barrier->waiting == barrier->threshold) {
        barrier->waiting = 0;
        barrier->generation++;
        WakeAllConditionVariable(&barrier->changed);
        ReleaseSRWLockExclusive(&barrier->lock);
        return BARRIER_SERIAL_THREAD;
    }
    while (generation == barrier->generation) {
        SleepConditionVariableSRW(&barrier->changed, &barrier->lock, INFINITE, 0);
    }
    ReleaseSRWLockExclusive(&barrier->lock);
    return 0;
}

LIBC_FN int sysv_pthread_mutex_consistent(void *mutex)
{
    (void)mutex;
    return LINUX_EINVAL; /* no mutex here is robust, so none is ever inconsistent */
}

LIBC_FN int sysv_pthread_mutexattr_setpshared(void *attributes, int shared)
{
    (void)attributes;
    (void)shared;
    return 0;
}

LIBC_FN int sysv_pthread_mutexattr_setrobust(void *attributes, int robust)
{
    (void)attributes;
    (void)robust;
    return 0;
}

LIBC_FN int sysv_pthread_attr_setscope(void *attributes, int scope)
{
    (void)attributes;
    (void)scope;
    return 0;
}

LIBC_FN int sysv_sched_getcpu(void)
{
    return (int)GetCurrentProcessorNumber();
}

/* glibc's device number layout (major in bits 8 to 19 and 32 up, minor in bits 0 to 7 and 12 up). */
LIBC_FN unsigned sysv_gnu_dev_major(uint64_t device)
{
    return (unsigned)(((device >> 8) & DEV_MAJOR_MASK) | ((device >> 32) & ~(uint64_t)DEV_MAJOR_MASK));
}

LIBC_FN unsigned sysv_gnu_dev_minor(uint64_t device)
{
    return (unsigned)((device & DEV_MINOR_MASK) | ((device >> 12) & ~(uint64_t)DEV_MINOR_MASK));
}

LIBC_FN uint64_t sysv_gnu_dev_makedev(unsigned major, unsigned minor)
{
    return (uint64_t)(minor & DEV_MINOR_MASK) | ((uint64_t)(major & DEV_MAJOR_MASK) << 8) | ((uint64_t)(minor & ~DEV_MINOR_MASK) << 12) |
           ((uint64_t)(major & ~DEV_MAJOR_MASK) << 32);
}

typedef struct {
    void *base;
    size_t length;
} IoVector;

/* Positioned reads and writes over a list of buffers, in order; a short transfer ends the call. */
LIBC_FN int64_t sysv_preadv(int fd, const IoVector *vectors, int count, int64_t offset)
{
    int64_t total = 0;
    for (int i = 0; i < count; i++) {
        int64_t got = sysv_pread(fd, vectors[i].base, vectors[i].length, offset + total);
        if (got < 0) {
            return total > 0 ? total : -1;
        }
        total += got;
        if ((size_t)got < vectors[i].length) {
            break;
        }
    }
    return total;
}

LIBC_FN int64_t sysv_pwritev(int fd, const IoVector *vectors, int count, int64_t offset)
{
    int64_t total = 0;
    for (int i = 0; i < count; i++) {
        int64_t wrote = sysv_pwrite(fd, vectors[i].base, vectors[i].length, offset + total);
        if (wrote < 0) {
            return total > 0 ? total : -1;
        }
        total += wrote;
        if ((size_t)wrote < vectors[i].length) {
            break;
        }
    }
    return total;
}

LIBC_FN int64_t sysv_preadv64(int fd, const IoVector *vectors, int count, int64_t offset)
{
    return sysv_preadv(fd, vectors, count, offset);
}

LIBC_FN int64_t sysv_pwritev64(int fd, const IoVector *vectors, int count, int64_t offset)
{
    return sysv_pwritev(fd, vectors, count, offset);
}

/* Message catalogs: none exist, so catopen fails and catgets returns the default text. */
LIBC_FN void *sysv_catopen(const char *name, int flag)
{
    (void)name;
    (void)flag;
    shim_set_errno(LINUX_ENOENT);
    return (void *)(intptr_t)-1;
}

LIBC_FN char *sysv_catgets(void *catalog, int set, int message, const char *fallback)
{
    (void)catalog;
    (void)set;
    (void)message;
    return (char *)fallback;
}

LIBC_FN int sysv_catclose(void *catalog)
{
    (void)catalog;
    return 0;
}

/* The program break cannot be moved (see sbrk). */
LIBC_FN int sysv_brk(void *address)
{
    (void)address;
    return shim_fail(LINUX_ENOMEM);
}

#define MAX_EXEC_ARGUMENTS 256

/* execle(3): the arguments up to a NULL, then the environment. Runs the program through execve. */
LIBC_FN int sysv_execle(const char *path, const char *first, ...)
{
    char *arguments[MAX_EXEC_ARGUMENTS];
    size_t count = 0;
    __builtin_sysv_va_list list;
    __builtin_sysv_va_start(list, first);
    const char *argument = first;
    while (count < MAX_EXEC_ARGUMENTS - 1 && argument != NULL) {
        arguments[count++] = (char *)argument;
        argument = __builtin_va_arg(list, const char *);
    }
    arguments[count] = NULL;
    char *const *environment = __builtin_va_arg(list, char *const *);
    __builtin_sysv_va_end(list);
    return sysv_execve(path, arguments, environment);
}

/* The high end of the main thread's stack, where glibc keeps the address of the initial stack: conservative garbage collectors (Ruby's) scan up to it. */
LIBC_DATA(void *, __libc_stack_end);

void shim_stack_end_init(void)
{
    MEMORY_BASIC_INFORMATION region = {0};
    int on_this_stack = 0;
    uintptr_t base = 0;
    uintptr_t high = 0;
    if (VirtualQuery(&on_this_stack, &region, sizeof(region)) != 0) {
        base = (uintptr_t)region.AllocationBase;
        high = base;
        while (VirtualQuery((void *)high, &region, sizeof(region)) != 0 && (uintptr_t)region.AllocationBase == base) {
            high += region.RegionSize;
        }
    }
    *(void **)shim_data_home(&crossport_data___libc_stack_end) = (void *)high;
}
