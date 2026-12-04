/*
 * File: tests/corpus/sched_affinity/sched_affinity.c
 * Purpose: sched_getaffinity and sched_setaffinity report and accept the processors the program may run on
 * Author: Akilesh
 * Date: 2026-12-04
 *
 * Prints no processor numbers or counts, which differ between machines, only whether each property holds.
 */

#define _GNU_SOURCE
#include <errno.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <sys/sysinfo.h>
#include <unistd.h>

static int g_failures;

static void expect(int condition, const char *what)
{
    printf("%s: %s\n", what, condition ? "ok" : "FAILED");
    g_failures += !condition;
}

int main(void)
{
    cpu_set_t set;
    CPU_ZERO(&set);
    expect(sched_getaffinity(0, sizeof(set), &set) == 0, "the affinity of this process can be read");
    int count = CPU_COUNT(&set);
    expect(count >= 1 && count <= get_nprocs_conf(), "the set holds at least one processor and no more than the machine has");
    expect(sched_getaffinity(getpid(), sizeof(set), &set) == 0, "the process id names the same process");
    int cpu = sched_getcpu();
    expect(cpu < 0 || CPU_ISSET(cpu, &set), "the processor the program runs on is in the set");

    errno = 0;
    expect(sched_getaffinity(0, 0, &set) == -1 && errno == EINVAL, "a zero-size set is invalid");
    errno = 0;
    expect(sched_getaffinity(getpid() + 100000, sizeof(set), &set) == -1 && errno == ESRCH, "an unknown process does not exist");

    expect(sched_setaffinity(0, sizeof(set), &set) == 0, "the set that was read can be set again");
    cpu_set_t empty;
    CPU_ZERO(&empty);
    errno = 0;
    expect(sched_setaffinity(0, sizeof(empty), &empty) == -1 && errno == EINVAL, "an empty set is refused");

    printf("failures: %d\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
