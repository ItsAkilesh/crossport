/*
 * File: shim/affinity.c
 * Purpose: sched_getaffinity and sched_setaffinity over the Windows process and thread affinity masks
 * Author: Akilesh
 * Date: 2026-12-04
 *
 * Found by the sweep: libnuma, which ffmpeg loads, prints a warning when sched_getaffinity fails. The Windows mask covers one processor group
 * (up to 64 processors), so a CPU set is the low 64 bits of the Linux one and the rest is zero. Only the calling process and thread can be
 * addressed, as everywhere else in the shim. The kernel's rules apply: the size must be a multiple of the word size and hold the whole mask.
 * The raw system call (libnuma uses it) returns the number of bytes written, the library function returns zero.
 */

#include <string.h>

#include "affinity.h"
#include "libc_abi.h"

LIBC_FN int sysv_getpid(void);

#define MASK_BYTES sizeof(DWORD_PTR)

static int is_valid_size(size_t size)
{
    return size >= MASK_BYTES && size % MASK_BYTES == 0;
}

static int is_own_process(int pid)
{
    return pid == 0 || pid == sysv_getpid();
}

/* x86-64 is little-endian, so the low bytes of the Windows mask are the first bytes of the Linux set. */
static DWORD_PTR load_mask(const unsigned char *in)
{
    DWORD_PTR mask = 0;
    memcpy(&mask, in, MASK_BYTES);
    return mask;
}

int64_t shim_affinity_get(int pid, size_t size, void *set)
{
    DWORD_PTR process_mask = 0;
    DWORD_PTR system_mask = 0;
    if (!is_valid_size(size) || set == NULL) {
        return shim_fail(LINUX_EINVAL);
    }
    if (!is_own_process(pid)) {
        return shim_fail(LINUX_ESRCH);
    }
    if (!GetProcessAffinityMask(GetCurrentProcess(), &process_mask, &system_mask)) {
        return shim_fail_from_win();
    }
    memset(set, 0, size);
    memcpy(set, &process_mask, MASK_BYTES);
    return MASK_BYTES;
}

int64_t shim_affinity_set(int pid, size_t size, const void *set)
{
    DWORD_PTR process_mask = 0;
    DWORD_PTR system_mask = 0;
    if (!is_valid_size(size) || set == NULL) {
        return shim_fail(LINUX_EINVAL);
    }
    if (!is_own_process(pid)) {
        return shim_fail(LINUX_ESRCH);
    }
    if (!GetProcessAffinityMask(GetCurrentProcess(), &process_mask, &system_mask)) {
        return shim_fail_from_win();
    }
    DWORD_PTR wanted = load_mask(set) & process_mask;
    if (wanted == 0) {
        return shim_fail(LINUX_EINVAL);
    }
    return SetThreadAffinityMask(GetCurrentThread(), wanted) != 0 ? 0 : shim_fail_from_win();
}

LIBC_FN int sysv_sched_getaffinity(int pid, size_t size, void *set)
{
    return shim_affinity_get(pid, size, set) < 0 ? -1 : 0;
}

LIBC_FN int sysv_sched_setaffinity(int pid, size_t size, const void *set)
{
    return (int)shim_affinity_set(pid, size, set);
}
