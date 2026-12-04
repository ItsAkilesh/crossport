/*
 * File: tests/corpus/fork_random/fork_random.c
 * Purpose: Random bytes work in a forked child and in a child of a child, and no two processes see the same bytes
 * Author: Akilesh
 * Date: 2026-12-04
 *
 * Windows' own generator ends a clone of a clone, so the shim seeds each forked child from its parent. The test
 * reads from getrandom and /dev/urandom in the parent, a child and a grandchild, passes the bytes up through a pipe,
 * and checks that every read succeeds, nothing is all zero, and all the values differ.
 */

#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/wait.h>
#include <unistd.h>

#define SAMPLE_BYTES 16
#define SAMPLES_PER_PROCESS 2
#define PROCESS_COUNT 4 /* parent, child, grandchild, second child */

static int g_failures;

static void expect(int condition, const char *what)
{
    printf("%s: %s\n", what, condition ? "ok" : "FAILED");
    g_failures += !condition;
}

/* Fills two samples: one from getrandom, one from /dev/urandom. Returns 1 when both reads worked. */
static int sample(unsigned char out[SAMPLES_PER_PROCESS][SAMPLE_BYTES])
{
    int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    int is_ok = fd >= 0 && getrandom(out[0], SAMPLE_BYTES, 0) == SAMPLE_BYTES && read(fd, out[1], SAMPLE_BYTES) == SAMPLE_BYTES;
    if (fd >= 0) {
        close(fd);
    }
    return is_ok;
}

static int is_all_zero(const unsigned char *bytes)
{
    for (int i = 0; i < SAMPLE_BYTES; i++) {
        if (bytes[i] != 0) {
            return 0;
        }
    }
    return 1;
}

static int send_sample(int fd)
{
    unsigned char out[SAMPLES_PER_PROCESS][SAMPLE_BYTES];
    int is_ok = sample(out);
    unsigned char marker = (unsigned char)is_ok;
    return write(fd, &marker, 1) == 1 && write(fd, out, sizeof(out)) == (ssize_t)sizeof(out);
}

static int read_exactly(int fd, void *buffer, size_t count)
{
    size_t done = 0;
    while (done < count) {
        ssize_t got = read(fd, (char *)buffer + done, count - done);
        if (got <= 0) {
            return 0;
        }
        done += (size_t)got;
    }
    return 1;
}

static pid_t fork_sender(int fd, int is_nested)
{
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        if (is_nested) {
            fflush(stdout);
            pid_t inner = fork();
            if (inner == 0) {
                _exit(send_sample(fd) ? 0 : 1);
            }
            int status = 0;
            waitpid(inner, &status, 0);
        }
        _exit(send_sample(fd) ? 0 : 1);
    }
    return pid;
}

int main(void)
{
    unsigned char all[PROCESS_COUNT][SAMPLES_PER_PROCESS][SAMPLE_BYTES];
    int ok[PROCESS_COUNT];
    int ends[2];
    if (pipe(ends) != 0) {
        return 2;
    }
    ok[0] = sample(all[0]);
    pid_t first = fork_sender(ends[1], 1);
    for (int i = 1; i < PROCESS_COUNT - 1; i++) {
        unsigned char marker = 0;
        ok[i] = read_exactly(ends[0], &marker, 1) && marker == 1 && read_exactly(ends[0], all[i], sizeof(all[i]));
    }
    pid_t second = fork_sender(ends[1], 0);
    unsigned char marker = 0;
    ok[PROCESS_COUNT - 1] = read_exactly(ends[0], &marker, 1) && marker == 1 && read_exactly(ends[0], all[PROCESS_COUNT - 1], sizeof(all[0]));
    int status = 0;
    waitpid(first, &status, 0);
    waitpid(second, &status, 0);

    int are_all_read = 1;
    int are_nonzero = 1;
    int are_distinct = 1;
    for (int i = 0; i < PROCESS_COUNT; i++) {
        are_all_read = are_all_read && ok[i];
        for (int a = 0; a < SAMPLES_PER_PROCESS; a++) {
            are_nonzero = are_nonzero && !is_all_zero(all[i][a]);
            for (int j = 0; j < PROCESS_COUNT; j++) {
                for (int b = 0; b < SAMPLES_PER_PROCESS; b++) {
                    are_distinct = are_distinct && ((i == j && a == b) || memcmp(all[i][a], all[j][b], SAMPLE_BYTES) != 0);
                }
            }
        }
    }
    expect(are_all_read, "getrandom and /dev/urandom work in a parent, a child and a grandchild");
    expect(are_nonzero, "random bytes are not all zero");
    expect(are_distinct, "every process and every source sees different bytes");
    printf("failures: %d\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
