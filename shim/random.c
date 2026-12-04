/*
 * File: shim/random.c
 * Purpose: Cryptographic random numbers from the system generator: getrandom, getentropy and arc4random
 * Author: Akilesh
 * Date: 2026-12-04
 */

#include "fork.h"
#include "libc_abi.h"
#include "random_clone.h"

#include <bcrypt.h>

#define GETENTROPY_MAX 256

int shim_random_fill(void *buffer, size_t count)
{
    uint8_t *bytes = (uint8_t *)buffer;
    if (shim_fork_is_child()) {
        return shim_random_clone_fill(buffer, count);
    }
    while (count > 0) {
        ULONG chunk = count > 0x10000000u ? 0x10000000u : (ULONG)count;
        if (BCryptGenRandom(NULL, bytes, chunk, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
            return shim_fail(LINUX_EIO);
        }
        bytes += chunk;
        count -= chunk;
    }
    return 0;
}

LIBC_FN int64_t sysv_getrandom(void *buffer, size_t count, unsigned flags)
{
    (void)flags;
    return shim_random_fill(buffer, count) == 0 ? (int64_t)count : -1;
}

LIBC_FN int sysv_getentropy(void *buffer, size_t count)
{
    if (count > GETENTROPY_MAX) {
        return shim_fail(LINUX_EIO);
    }
    return shim_random_fill(buffer, count);
}

LIBC_FN uint32_t sysv_arc4random(void)
{
    uint32_t value = 0;
    shim_random_fill(&value, sizeof(value));
    return value;
}

LIBC_FN void sysv_arc4random_buf(void *buffer, size_t count)
{
    shim_random_fill(buffer, count);
}

/* A uniformly distributed value below `bound`, by rejecting the biased top of the range. */
LIBC_FN uint32_t sysv_arc4random_uniform(uint32_t bound)
{
    if (bound < 2) {
        return 0;
    }
    uint32_t minimum = (uint32_t)(-bound) % bound;
    uint32_t value;
    do {
        value = sysv_arc4random();
    } while (value < minimum);
    return value % bound;
}
