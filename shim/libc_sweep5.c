/*
 * File: shim/libc_sweep5.c
 * Purpose: Small C library functions the fourth sweep and the survey still found missing: __isoc23_vsscanf, __recvfrom_chk, llrint, scalbn, scalbl,
 *          nexttowardl, wctrans and towctrans, swab, ftime, versionsort64, and no-op or failing forms of the process, scheduling and lookup calls
 * Author: Akilesh
 * Date: 2026-12-01
 *
 * The no-op forms (mlockall, pthread_setcanceltype and the process-shared attribute setters) are correct on this platform: nothing is paged out
 * under the program's control, cancellation is not asynchronous, and the shim's locks work between threads of one process only. The failing forms
 * return the error the missing facility would, so a program takes its fallback path.
 */

#include <math.h>
#include <string.h>
#include <time.h>

#include "libc_abi.h"

enum { WCTRANS_NONE = 0, WCTRANS_TOUPPER = 1, WCTRANS_TOLOWER = 2 };
#define TIMEB_MILLISECONDS_PER_SECOND 1000

LIBC_FN int sysv_vsscanf(const char *text, const char *format, __builtin_sysv_va_list ap);
LIBC_FN int64_t sysv_recvfrom(int fd, void *buffer, size_t length, int flags, void *address, uint32_t *address_length);
LIBC_FN int sysv_strverscmp(const char *first, const char *second);
LIBC_FN uint32_t sysv_towupper(uint32_t character);
LIBC_FN uint32_t sysv_towlower(uint32_t character);
LIBC_FN NORETURN void sysv___chk_fail(void);
LIBC_FN int sysv_clock_gettime(int clock, void *timespec_out);

LIBC_FN int sysv___isoc23_vsscanf(const char *text, const char *format, __builtin_sysv_va_list ap)
{
    return sysv_vsscanf(text, format, ap);
}

LIBC_FN int64_t sysv___recvfrom_chk(int fd, void *buffer, size_t length, size_t buffer_size, int flags, void *address, uint32_t *address_length)
{
    if (length > buffer_size) {
        sysv___chk_fail();
    }
    return sysv_recvfrom(fd, buffer, length, flags, address, address_length);
}

LIBC_FN int64_t sysv_llrint(double value)
{
    return llrint(value);
}

LIBC_FN double sysv_scalbn(double value, int exponent)
{
    return scalbn(value, exponent);
}

LIBC_FN long double sysv_scalbl(long double value, long double exponent)
{
    return scalbnl(value, (int)exponent);
}

LIBC_FN long double sysv_nexttowardl(long double from, long double toward)
{
    return nextafterl(from, toward);
}

LIBC_FN uint64_t sysv_wctrans(const char *name)
{
    if (strcmp(name, "toupper") == 0) {
        return WCTRANS_TOUPPER;
    }
    return strcmp(name, "tolower") == 0 ? WCTRANS_TOLOWER : WCTRANS_NONE;
}

LIBC_FN uint32_t sysv_towctrans(uint32_t character, uint64_t mapping)
{
    if (mapping == WCTRANS_TOUPPER) {
        return sysv_towupper(character);
    }
    return mapping == WCTRANS_TOLOWER ? sysv_towlower(character) : character;
}

/* Copies n bytes (rounded down to a pair) swapping each pair of adjacent bytes. */
LIBC_FN void sysv_swab(const void *from, void *to, int64_t count)
{
    const unsigned char *source = from;
    unsigned char *destination = to;
    for (int64_t i = 0; i + 1 < count; i += 2) {
        unsigned char low = source[i];
        destination[i] = source[i + 1];
        destination[i + 1] = low;
    }
}

/* struct timeb: seconds, milliseconds, minutes west of UTC and a daylight-saving flag. */
typedef struct {
    int64_t seconds;
    uint16_t milliseconds;
    int16_t timezone_minutes;
    int16_t is_daylight;
} TimeBuffer;

LIBC_FN int sysv_ftime(TimeBuffer *buffer)
{
    struct {
        int64_t seconds;
        int64_t nanoseconds;
    } now;
    sysv_clock_gettime(0, &now);
    buffer->seconds = now.seconds;
    buffer->milliseconds = (uint16_t)(now.nanoseconds / (1000000000 / TIMEB_MILLISECONDS_PER_SECOND));
    buffer->timezone_minutes = 0;
    buffer->is_daylight = 0;
    return 0;
}

LIBC_FN int sysv_versionsort64(const char *const *first, const char *const *second)
{
    /* d_name sits 19 bytes into a glibc dirent64. */
    enum { NAME_OFFSET = 19 };
    return sysv_strverscmp(*(const char *const *)first + NAME_OFFSET, *(const char *const *)second + NAME_OFFSET);
}

LIBC_FN float sysv_jnf(int order, float value)
{
    return (float)_jn(order, value);
}

LIBC_FN float sysv_ynf(int order, float value)
{
    return (float)_yn(order, value);
}

LIBC_FN int64_t sysv_gethostid(void)
{
    return 0;
}

LIBC_FN int sysv_posix_fadvise64(int fd, int64_t offset, int64_t length, int advice)
{
    (void)fd;
    (void)offset;
    (void)length;
    (void)advice;
    return 0;
}

LIBC_FN int sysv_mlockall(int flags)
{
    (void)flags;
    return 0;
}

LIBC_FN int sysv_munlockall(void)
{
    return 0;
}

LIBC_FN int sysv_pthread_setcanceltype(int type, int *old_type)
{
    (void)type;
    if (old_type != NULL) {
        *old_type = 0;
    }
    return 0;
}

LIBC_FN int sysv_pthread_condattr_setpshared(void *attribute, int shared)
{
    (void)attribute;
    (void)shared;
    return 0;
}

LIBC_FN int sysv_pthread_rwlockattr_setpshared(void *attribute, int shared)
{
    (void)attribute;
    (void)shared;
    return 0;
}

LIBC_FN int sysv_pthread_mutexattr_setprotocol(void *attribute, int protocol)
{
    (void)attribute;
    (void)protocol;
    return 0;
}

LIBC_FN int sysv_posix_spawn_file_actions_addtcsetpgrp_np(void *actions, int fd)
{
    (void)actions;
    (void)fd;
    return 0;
}

/* The scheduling parameter is a single int priority; every thread runs at priority 0 as far as the program can tell. */
LIBC_FN int sysv_sched_getparam(int process, int *parameter)
{
    (void)process;
    *parameter = 0;
    return 0;
}

LIBC_FN int64_t sysv_dladdr1(const void *address, void *info, void **extra, int flags)
{
    (void)address;
    (void)info;
    (void)extra;
    (void)flags;
    return 0;
}

LIBC_FN int sysv_dlinfo(void *handle, int request, void *argument)
{
    (void)handle;
    (void)request;
    (void)argument;
    return -1;
}

LIBC_FN void *sysv_if_nameindex(void)
{
    shim_set_errno(LINUX_ENOSYS);
    return NULL;
}

LIBC_FN void sysv_if_freenameindex(void *list)
{
    (void)list;
}

LIBC_FN void *sysv_getnetent(void)
{
    return NULL;
}

LIBC_FN const char *sysv_hstrerror(int error_number)
{
    (void)error_number;
    return "Unknown host";
}

LIBC_FN int sysv_res_search(const char *name, int class, int type, unsigned char *answer, int length)
{
    (void)name;
    (void)class;
    (void)type;
    (void)answer;
    (void)length;
    return -1;
}

LIBC_FN int sysv_shm_open(const char *name, int flags, uint32_t mode)
{
    (void)name;
    (void)flags;
    (void)mode;
    return shim_fail(LINUX_ENOSYS);
}

LIBC_FN int sysv_shm_unlink(const char *name)
{
    (void)name;
    return shim_fail(LINUX_ENOSYS);
}
