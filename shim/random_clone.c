/*
 * File: shim/random_clone.c
 * Purpose: A ChaCha20 generator for a forked child, seeded by its parent, because the system generator kills a clone of a clone
 * Author: Akilesh
 * Date: 2026-12-04
 *
 * BCryptGenRandom ends a process that is a clone of a clone (exit code 10, no message), and RtlGenRandom fails there, so a
 * forked child cannot ask Windows for random bytes. Its parent draws a fresh 256-bit seed for it just before the clone
 * (through the generator the parent itself uses), and the child expands the seed with ChaCha20, replacing the key after
 * every request so that earlier output cannot be recovered from the state. Each child gets its own seed, so siblings
 * and cousins never share a stream.
 */

#include "libc_abi.h"
#include "fork.h"
#include "random_clone.h"

#define SEED_BYTES 32
#define BLOCK_BYTES 64
#define STATE_WORDS 16
#define KEY_WORDS 8
#define ROUNDS 20
#define COUNTER_WORD 12
#define NONCE_WORD 13

static const uint32_t CONSTANTS[4] = {0x61707865u, 0x3320646eu, 0x79622d32u, 0x6b206574u}; /* "expand 32-byte k" */

static uint8_t g_pending_seed[SEED_BYTES];
static uint32_t g_state[STATE_WORDS];
static int g_has_seed;
static SRWLOCK g_clone_random_lock = SRWLOCK_INIT;

static uint32_t rotate_left(uint32_t value, unsigned count)
{
    return (value << count) | (value >> (32u - count));
}

static void quarter_round(uint32_t *x, int a, int b, int c, int d)
{
    x[a] += x[b];
    x[d] = rotate_left(x[d] ^ x[a], 16);
    x[c] += x[d];
    x[b] = rotate_left(x[b] ^ x[c], 12);
    x[a] += x[b];
    x[d] = rotate_left(x[d] ^ x[a], 8);
    x[c] += x[d];
    x[b] = rotate_left(x[b] ^ x[c], 7);
}

/* One ChaCha20 block of the state, written little-endian. */
static void block(const uint32_t state[STATE_WORDS], uint8_t out[BLOCK_BYTES])
{
    uint32_t x[STATE_WORDS];
    CopyMemory(x, state, sizeof(x));
    for (int round = 0; round < ROUNDS; round += 2) {
        quarter_round(x, 0, 4, 8, 12);
        quarter_round(x, 1, 5, 9, 13);
        quarter_round(x, 2, 6, 10, 14);
        quarter_round(x, 3, 7, 11, 15);
        quarter_round(x, 0, 5, 10, 15);
        quarter_round(x, 1, 6, 11, 12);
        quarter_round(x, 2, 7, 8, 13);
        quarter_round(x, 3, 4, 9, 14);
    }
    for (int i = 0; i < STATE_WORDS; i++) {
        uint32_t word = x[i] + state[i];
        for (int byte = 0; byte < 4; byte++) {
            out[4 * i + byte] = (uint8_t)(word >> (8 * byte));
        }
    }
}

static void set_key(const uint8_t key[SEED_BYTES])
{
    CopyMemory(g_state, CONSTANTS, sizeof(CONSTANTS));
    for (int i = 0; i < KEY_WORDS; i++) {
        g_state[4 + i] = (uint32_t)key[4 * i] | (uint32_t)key[4 * i + 1] << 8 | (uint32_t)key[4 * i + 2] << 16 | (uint32_t)key[4 * i + 3] << 24;
    }
    g_state[COUNTER_WORD] = 0;
}

void shim_random_prepare_fork(void)
{
    if (shim_random_fill(g_pending_seed, sizeof(g_pending_seed)) != 0) {
        SecureZeroMemory(g_pending_seed, sizeof(g_pending_seed));
    }
}

void shim_random_after_fork_parent(void)
{
    SecureZeroMemory(g_pending_seed, sizeof(g_pending_seed));
}

void shim_random_enter_child(void)
{
    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    InitializeSRWLock(&g_clone_random_lock);
    set_key(g_pending_seed);
    g_state[NONCE_WORD] = GetCurrentProcessId();
    g_state[NONCE_WORD + 1] = (uint32_t)counter.LowPart;
    g_state[NONCE_WORD + 2] = (uint32_t)counter.HighPart;
    SecureZeroMemory(g_pending_seed, sizeof(g_pending_seed));
    g_has_seed = 1;
}

/* Gives out the next block and, after the request, replaces the key with the tail of a further block. */
int shim_random_clone_fill(void *buffer, size_t count)
{
    uint8_t *bytes = (uint8_t *)buffer;
    uint8_t output[BLOCK_BYTES];
    if (!g_has_seed) {
        return shim_fail(LINUX_EIO);
    }
    AcquireSRWLockExclusive(&g_clone_random_lock);
    while (count > 0) {
        size_t take = count < BLOCK_BYTES ? count : BLOCK_BYTES;
        block(g_state, output);
        g_state[COUNTER_WORD]++;
        CopyMemory(bytes, output, take);
        bytes += take;
        count -= take;
    }
    block(g_state, output);
    g_state[COUNTER_WORD]++;
    set_key(output + BLOCK_BYTES - SEED_BYTES);
    SecureZeroMemory(output, sizeof(output));
    ReleaseSRWLockExclusive(&g_clone_random_lock);
    return 0;
}
