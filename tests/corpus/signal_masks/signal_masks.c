/*
 * File: tests/corpus/signal_masks/signal_masks.c
 * Purpose: Signal masks, pending signals, sigaction masks and flags, and calls interrupted by a handler (EINTR)
 * Author: Akilesh
 * Date: 2026-12-04
 *
 * Every check prints ok or FAILED, so the output is the same on every system. Timers are real-time (setitimer) and short.
 */

#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define TIMER_MICROSECONDS 80000
#define LONG_SLEEP_SECONDS 10
#define EVENT_LIMIT 16

static int g_failures;
static volatile sig_atomic_t g_runs;
static volatile sig_atomic_t g_events[EVENT_LIMIT];
static volatile sig_atomic_t g_event_count;
static int g_write_end = -1;

static void expect(int condition, const char *what)
{
    printf("%s: %s\n", what, condition ? "ok" : "FAILED");
    g_failures += !condition;
}

static void note(int event)
{
    if (g_event_count < EVENT_LIMIT) {
        g_events[g_event_count++] = (sig_atomic_t)event;
    }
}

static void install(int number, void (*handler)(int), int flags, int blocked_during)
{
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = handler;
    action.sa_flags = flags;
    sigemptyset(&action.sa_mask);
    if (blocked_during != 0) {
        sigaddset(&action.sa_mask, blocked_during);
    }
    sigaction(number, &action, NULL);
}

static void count_run(int number)
{
    (void)number;
    g_runs++;
}

static void arm_timer(void)
{
    struct itimerval timer = {{0, 0}, {0, TIMER_MICROSECONDS}};
    setitimer(ITIMER_REAL, &timer, NULL);
}

static void test_block_and_unblock(void)
{
    sigset_t set;
    sigset_t pending;
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);
    install(SIGUSR1, count_run, 0, 0);
    g_runs = 0;
    expect(sigprocmask(SIG_BLOCK, &set, NULL) == 0, "SIGUSR1 can be blocked");
    raise(SIGUSR1);
    expect(g_runs == 0, "a blocked signal does not run its handler");
    sigpending(&pending);
    expect(sigismember(&pending, SIGUSR1) == 1, "it is pending");
    sigprocmask(SIG_UNBLOCK, &set, NULL);
    expect(g_runs == 1, "unblocking runs the handler before sigprocmask returns");
    sigpending(&pending);
    expect(sigismember(&pending, SIGUSR1) == 0, "it is no longer pending");
    sigset_t old;
    sigprocmask(SIG_BLOCK, &set, NULL);
    sigprocmask(SIG_SETMASK, NULL, &old);
    expect(sigismember(&old, SIGUSR1) == 1, "the mask can be read back");
    expect(pthread_sigmask(SIG_UNBLOCK, &set, NULL) == 0 && sigprocmask(SIG_SETMASK, NULL, &old) == 0 && sigismember(&old, SIGUSR1) == 0,
           "pthread_sigmask changes the same mask");
}

static void handler_raising_second(int number)
{
    (void)number;
    note(1);
    raise(SIGUSR2);
    note(2);
}

static void handler_second(int number)
{
    (void)number;
    note(3);
}

static void test_action_mask(void)
{
    g_event_count = 0;
    install(SIGUSR1, handler_raising_second, 0, SIGUSR2);
    install(SIGUSR2, handler_second, 0, 0);
    raise(SIGUSR1);
    expect(g_event_count == 3 && g_events[0] == 1 && g_events[1] == 2 && g_events[2] == 3,
           "a signal in the action's mask waits until the handler returns");
}

static void handler_raising_itself(int number)
{
    note(10 + (int)g_event_count);
    if (g_event_count < 2) {
        raise(number);
    }
    note(20);
}

static void test_defer_and_nodefer(void)
{
    g_event_count = 0;
    install(SIGUSR1, handler_raising_itself, 0, 0);
    raise(SIGUSR1);
    expect(g_event_count == 4 && g_events[0] == 10 && g_events[1] == 20 && g_events[2] == 12 && g_events[3] == 20,
           "the signal being handled is held back until its handler returns");
    g_event_count = 0;
    install(SIGUSR1, handler_raising_itself, SA_NODEFER, 0);
    raise(SIGUSR1);
    expect(g_event_count == 4 && g_events[0] == 10 && g_events[1] == 11 && g_events[2] == 20 && g_events[3] == 20,
           "with SA_NODEFER it runs inside itself");
}

static void test_reset_hand(void)
{
    struct sigaction now;
    g_runs = 0;
    install(SIGUSR1, count_run, SA_RESETHAND, 0);
    raise(SIGUSR1);
    sigaction(SIGUSR1, NULL, &now);
    expect(g_runs == 1 && now.sa_handler == SIG_DFL, "SA_RESETHAND restores the default action");
    install(SIGUSR1, count_run, SA_RESTART, SIGUSR2);
    sigaction(SIGUSR1, NULL, &now);
    expect(now.sa_handler == count_run && (now.sa_flags & SA_RESTART) != 0 && sigismember(&now.sa_mask, SIGUSR2) == 1,
           "sigaction reports the flags and mask it was given");
}

static void test_sigwait(void)
{
    sigset_t set;
    int number = 0;
    siginfo_t info;
    struct timespec brief = {0, 50000000};
    sigemptyset(&set);
    sigaddset(&set, SIGUSR2);
    g_event_count = 0;
    install(SIGUSR2, handler_second, 0, 0);
    sigprocmask(SIG_BLOCK, &set, NULL);
    raise(SIGUSR2);
    expect(sigwait(&set, &number) == 0 && number == SIGUSR2, "sigwait takes a pending signal");
    expect(g_event_count == 0, "and does not run its handler");
    errno = 0;
    expect(sigtimedwait(&set, &info, &brief) == -1 && errno == EAGAIN, "sigtimedwait times out with EAGAIN");
    raise(SIGUSR2);
    expect(sigtimedwait(&set, &info, &brief) == SIGUSR2 && info.si_signo == SIGUSR2, "sigtimedwait returns a pending signal");
    sigprocmask(SIG_UNBLOCK, &set, NULL);
}

static void test_sleep_interrupted(void)
{
    struct timespec request = {LONG_SLEEP_SECONDS, 0};
    struct timespec left = {0, 0};
    g_runs = 0;
    install(SIGALRM, count_run, 0, 0);
    arm_timer();
    unsigned remaining = sleep(LONG_SLEEP_SECONDS);
    expect(g_runs == 1 && remaining > 0 && remaining <= LONG_SLEEP_SECONDS, "sleep returns early, with time left, when a handler runs");
    arm_timer();
    errno = 0;
    expect(nanosleep(&request, &left) == -1 && errno == EINTR && left.tv_sec > 0, "nanosleep fails with EINTR and reports the time left");
    arm_timer();
    errno = 0;
    expect(usleep(LONG_SLEEP_SECONDS * 1000000u) == -1 && errno == EINTR, "usleep fails with EINTR");
    arm_timer();
    errno = 0;
    expect(poll(NULL, 0, LONG_SLEEP_SECONDS * 1000) == -1 && errno == EINTR, "poll fails with EINTR");
    arm_timer();
    errno = 0;
    expect(pause() == -1 && errno == EINTR, "pause fails with EINTR");
}

static void test_sigsuspend(void)
{
    sigset_t block;
    sigset_t open;
    sigset_t now;
    sigemptyset(&block);
    sigaddset(&block, SIGALRM);
    sigemptyset(&open);
    sigprocmask(SIG_BLOCK, &block, NULL);
    g_runs = 0;
    arm_timer();
    errno = 0;
    expect(sigsuspend(&open) == -1 && errno == EINTR && g_runs == 1, "sigsuspend returns after the handler ran");
    sigprocmask(SIG_SETMASK, NULL, &now);
    expect(sigismember(&now, SIGALRM) == 1, "and puts the old mask back");
    sigprocmask(SIG_UNBLOCK, &block, NULL);
}

static void write_from_handler(int number)
{
    (void)number;
    if (write(g_write_end, "x", 1) != 1) {
        g_failures++;
    }
}

static void test_read_interrupted(void)
{
    int ends[2];
    char byte = 0;
    if (pipe(ends) != 0) {
        g_failures++;
        return;
    }
    g_runs = 0;
    install(SIGALRM, count_run, 0, 0);
    arm_timer();
    errno = 0;
    expect(read(ends[0], &byte, 1) == -1 && errno == EINTR && g_runs == 1, "read on a pipe fails with EINTR when a handler runs");
    g_write_end = ends[1];
    install(SIGALRM, write_from_handler, SA_RESTART, 0);
    arm_timer();
    expect(read(ends[0], &byte, 1) == 1 && byte == 'x', "with SA_RESTART the read starts again and gets what the handler wrote");
    close(ends[0]);
    close(ends[1]);
}

static void test_wait_interrupted(void)
{
    int status = 0;
    fflush(stdout);
    pid_t child = fork();
    if (child == 0) {
        sleep(1);
        _exit(7);
    }
    install(SIGALRM, count_run, 0, 0);
    arm_timer();
    errno = 0;
    expect(waitpid(child, &status, 0) == -1 && errno == EINTR, "waitpid fails with EINTR when a handler runs");
    expect(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 7, "and works when called again");
}

int main(void)
{
    test_block_and_unblock();
    test_action_mask();
    test_defer_and_nodefer();
    test_reset_hand();
    test_sigwait();
    test_sleep_interrupted();
    test_sigsuspend();
    test_read_interrupted();
    test_wait_interrupted();
    printf("failures: %d\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
