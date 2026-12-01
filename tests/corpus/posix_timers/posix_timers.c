/*
 * File: tests/corpus/posix_timers/posix_timers.c
 * Purpose: POSIX timers: SIGEV_SIGNAL handler, SIGEV_THREAD callback, interval ticks, gettime after expiry, overrun, errors, deletion
 * Author: Akilesh
 * Date: 2026-12-01
 *
 * Output is deterministic: tick counts are reported only as "in range" within a generous tolerance.
 */

#define _GNU_SOURCE
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define NANOS 1000000000L
#define POLL_STEP_NS 2000000L
#define WAIT_LIMIT_MS 3000

static volatile sig_atomic_t g_signal_count;
static volatile sig_atomic_t g_thread_count;
static volatile int g_thread_value;

static void on_signal(int number)
{
    if (number == SIGUSR1) {
        g_signal_count++;
    }
}

static void on_thread(union sigval value)
{
    g_thread_value = value.sival_int;
    g_thread_count++;
}

static void sleep_ms(long milliseconds)
{
    struct timespec pause = {milliseconds / 1000, (milliseconds % 1000) * 1000000L};
    nanosleep(&pause, NULL);
}

static int wait_for(volatile sig_atomic_t *counter, int wanted)
{
    for (int waited = 0; waited < WAIT_LIMIT_MS; waited++) {
        if (*counter >= wanted) {
            return 1;
        }
        sleep_ms(1);
    }
    return 0;
}

static struct itimerspec spec(long first_ms, long interval_ms)
{
    struct itimerspec value = {{interval_ms / 1000, (interval_ms % 1000) * 1000000L}, {first_ms / 1000, (first_ms % 1000) * 1000000L}};
    return value;
}

static timer_t make(clockid_t clock, int notify, int number)
{
    struct sigevent event;
    timer_t id = 0;
    memset(&event, 0, sizeof(event));
    event.sigev_notify = notify;
    event.sigev_signo = number;
    event.sigev_value.sival_int = 42;
    event.sigev_notify_function = on_thread;
    if (timer_create(clock, &event, &id) != 0) {
        printf("timer_create failed %d\n", errno);
    }
    return id;
}

static void test_signal_one_shot(void)
{
    timer_t id = make(CLOCK_MONOTONIC, SIGEV_SIGNAL, SIGUSR1);
    struct itimerspec value = spec(30, 0);
    printf("settime %d\n", timer_settime(id, 0, &value, NULL));
    struct itimerspec left;
    timer_gettime(id, &left);
    printf("armed: %d\n", left.it_value.tv_sec == 0 && left.it_value.tv_nsec > 0 && left.it_value.tv_nsec <= 30000000L);
    printf("signal delivered: %d\n", wait_for(&g_signal_count, 1));
    sleep_ms(60);
    printf("signal count: %d\n", (int)g_signal_count);
    timer_gettime(id, &left);
    printf("after expiry: %ld %ld\n", (long)left.it_value.tv_sec, left.it_value.tv_nsec);
    printf("delete %d\n", timer_delete(id));
}

static void test_thread(void)
{
    timer_t id = make(CLOCK_REALTIME, SIGEV_THREAD, 0);
    struct itimerspec value = spec(20, 0);
    printf("thread settime %d\n", timer_settime(id, 0, &value, NULL));
    printf("thread delivered: %d\n", wait_for(&g_thread_count, 1));
    printf("thread value: %d\n", g_thread_value);
    timer_delete(id);
}

static void test_interval(void)
{
    g_signal_count = 0;
    timer_t id = make(CLOCK_MONOTONIC, SIGEV_SIGNAL, SIGUSR1);
    struct itimerspec value = spec(10, 10);
    timer_settime(id, 0, &value, NULL);
    for (int slept = 0; slept < 50; slept++) {
        sleep_ms(10);
    }
    struct itimerspec none = spec(0, 0);
    timer_settime(id, 0, &none, NULL);
    int ticks = g_signal_count;
    printf("interval ticks in range: %d\n", ticks >= 20 && ticks <= 55);
    sleep_ms(50);
    printf("stopped: %d\n", ticks == g_signal_count);
    printf("overrun valid: %d\n", timer_getoverrun(id) >= 0);
    timer_delete(id);
}

static void test_absolute(void)
{
    g_signal_count = 0;
    timer_t id = make(CLOCK_REALTIME, SIGEV_SIGNAL, SIGUSR1);
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    struct itimerspec value = {{0, 0}, {now.tv_sec, now.tv_nsec + 40000000L}};
    if (value.it_value.tv_nsec >= NANOS) {
        value.it_value.tv_nsec -= NANOS;
        value.it_value.tv_sec++;
    }
    timer_settime(id, TIMER_ABSTIME, &value, NULL);
    printf("absolute delivered: %d\n", wait_for(&g_signal_count, 1));
    timer_delete(id);
}

static void test_none_and_errors(void)
{
    timer_t id = make(CLOCK_MONOTONIC, SIGEV_NONE, 0);
    struct itimerspec value = spec(5000, 0);
    timer_settime(id, 0, &value, NULL);
    struct itimerspec left;
    timer_gettime(id, &left);
    printf("none pending: %d\n", left.it_value.tv_sec >= 4);
    struct itimerspec old;
    value = spec(0, 0);
    timer_settime(id, 0, &value, &old);
    printf("old value: %d\n", old.it_value.tv_sec >= 4);
    int result;
    struct itimerspec bad = {{0, 0}, {0, NANOS}};
    errno = 0;
    result = timer_settime(id, 0, &bad, NULL);
    printf("bad nsec: %d %d\n", result, errno);
    timer_delete(id);
    errno = 0;
    result = timer_settime(id, 0, &value, NULL);
    printf("settime after delete: %d %d\n", result, errno);
    errno = 0;
    result = timer_delete(id);
    printf("delete twice: %d %d\n", result, errno);
    struct sigevent event;
    memset(&event, 0, sizeof(event));
    event.sigev_notify = SIGEV_SIGNAL;
    event.sigev_signo = 999;
    errno = 0;
    result = timer_create(CLOCK_MONOTONIC, &event, &id);
    printf("bad signal: %d %d\n", result, errno);
    errno = 0;
    result = timer_create(12345, NULL, &id);
    printf("bad clock: %d %d\n", result, errno);
}

int main(void)
{
    signal(SIGUSR1, on_signal);
    test_signal_one_shot();
    test_thread();
    test_interval();
    test_absolute();
    test_none_and_errors();
    return 0;
}
