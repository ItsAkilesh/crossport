/*
 * File: tests/corpus/fork_signals/fork_signals.c
 * Purpose: Exercise signals between a process and the processes it forked: handlers, ignoring, default actions and exit status
 * Author: Akilesh
 * Date: 2026-12-04
 *
 * Handlers only set a flag or call _exit, and the waiting side polls, so the program behaves the same whether the handler
 * interrupts the main thread (Linux) or runs on a helper thread (Crossport). Every fork is preceded by fflush.
 */

#define _GNU_SOURCE
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define HANDLED_EXIT_CODE 7
#define HANDLER_EXIT_CODE 9
#define IGNORED_EXIT_CODE 4
#define POLL_NANOSECONDS 2000000L
#define WAIT_LIMIT_MS 8000
#define NANOSECONDS_PER_MILLISECOND 1000000L
#define READY_BYTE 'r'

static volatile sig_atomic_t g_flag;
static int g_failures;

static void expect(int condition, const char *what)
{
    printf("%s: %s\n", what, condition ? "ok" : "FAILED");
    g_failures += !condition;
}

static void set_flag(int signal_number)
{
    g_flag = signal_number;
}

static void exit_from_handler(int signal_number)
{
    (void)signal_number;
    _exit(HANDLER_EXIT_CODE);
}

/* Polls until the flag is set or the limit passes. Returns 1 if it was set. */
static int wait_for_flag(void)
{
    struct timespec pause = {.tv_sec = 0, .tv_nsec = POLL_NANOSECONDS};
    for (int waited = 0; waited < WAIT_LIMIT_MS && g_flag == 0; waited += (int)(POLL_NANOSECONDS / NANOSECONDS_PER_MILLISECOND)) {
        nanosleep(&pause, NULL);
    }
    return g_flag != 0;
}

static void install(int signal_number, void (*handler)(int))
{
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = handler;
    sigemptyset(&action.sa_mask);
    sigaction(signal_number, &action, NULL);
}

/* The child writes a byte when its handler is installed; the parent waits for it before sending. */
/* Also clears the flag, so a child forked afterwards does not inherit one an earlier test left set. */
static void open_ready(int ends[2])
{
    g_flag = 0;
    if (pipe(ends) != 0) {
        perror("pipe");
        exit(2);
    }
}

static void wait_for_ready(int fd)
{
    char byte = 0;
    if (read(fd, &byte, 1) != 1 || byte != READY_BYTE) {
        g_failures++;
    }
}

static void say_ready(int fd)
{
    char byte = READY_BYTE;
    if (write(fd, &byte, 1) != 1) {
        _exit(2);
    }
}

static void test_handler_in_child(void)
{
    int ready[2];
    open_ready(ready);
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        install(SIGUSR1, set_flag);
        say_ready(ready[1]);
        _exit(wait_for_flag() && g_flag == SIGUSR1 ? HANDLED_EXIT_CODE : 1);
    }
    wait_for_ready(ready[0]);
    expect(kill(pid, SIGUSR1) == 0, "kill reports success for a child");
    int status = 0;
    waitpid(pid, &status, 0);
    expect(WIFEXITED(status) && WEXITSTATUS(status) == HANDLED_EXIT_CODE, "the child's handler ran with the signal number");
}

static void test_handler_that_exits(void)
{
    int ready[2];
    open_ready(ready);
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        install(SIGUSR2, exit_from_handler);
        say_ready(ready[1]);
        wait_for_flag();
        _exit(1);
    }
    wait_for_ready(ready[0]);
    kill(pid, SIGUSR2);
    int status = 0;
    waitpid(pid, &status, 0);
    expect(WIFEXITED(status) && WEXITSTATUS(status) == HANDLER_EXIT_CODE, "a handler that calls _exit ends the child cleanly");
}

static void test_ignored_signal(void)
{
    int ready[2];
    open_ready(ready);
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        signal(SIGUSR1, SIG_IGN);
        say_ready(ready[1]);
        struct timespec pause = {.tv_sec = 0, .tv_nsec = 200 * NANOSECONDS_PER_MILLISECOND};
        nanosleep(&pause, NULL);
        _exit(IGNORED_EXIT_CODE);
    }
    wait_for_ready(ready[0]);
    kill(pid, SIGUSR1);
    int status = 0;
    waitpid(pid, &status, 0);
    expect(WIFEXITED(status) && WEXITSTATUS(status) == IGNORED_EXIT_CODE, "an ignored signal does not end the child");
}

static void test_default_action_kills(void)
{
    int ready[2];
    open_ready(ready);
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        say_ready(ready[1]);
        wait_for_flag();
        _exit(1);
    }
    wait_for_ready(ready[0]);
    kill(pid, SIGTERM);
    int status = 0;
    waitpid(pid, &status, 0);
    expect(WIFSIGNALED(status) && WTERMSIG(status) == SIGTERM, "the default action of SIGTERM ends the child and waitpid reports it");
}

static void test_ignored_by_default(void)
{
    int ready[2];
    open_ready(ready);
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        say_ready(ready[1]);
        struct timespec pause = {.tv_sec = 0, .tv_nsec = 200 * NANOSECONDS_PER_MILLISECOND};
        nanosleep(&pause, NULL);
        _exit(IGNORED_EXIT_CODE);
    }
    wait_for_ready(ready[0]);
    kill(pid, SIGWINCH);
    int status = 0;
    waitpid(pid, &status, 0);
    expect(WIFEXITED(status) && WEXITSTATUS(status) == IGNORED_EXIT_CODE, "SIGWINCH is ignored by default");
}

static void test_child_signals_parent(void)
{
    g_flag = 0;
    install(SIGUSR1, set_flag);
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        _exit(kill(getppid(), SIGUSR1) == 0 ? 0 : 1);
    }
    expect(wait_for_flag() && g_flag == SIGUSR1, "a child can signal its parent");
    int status = 0;
    waitpid(pid, &status, 0);
    expect(WIFEXITED(status) && WEXITSTATUS(status) == 0, "the signalling child exits normally");
    signal(SIGUSR1, SIG_DFL);
}

static void test_signal_to_a_reaped_child(void)
{
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        _exit(0);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    errno = 0;
    expect(kill(pid, SIGUSR1) == -1 && errno == ESRCH, "a signal to a child that was reaped fails with ESRCH");
}

static void test_sibling_pair_like_rsync(void)
{
    int ready[2];
    open_ready(ready);
    fflush(stdout);
    pid_t receiver = fork();
    if (receiver == 0) {
        install(SIGUSR2, exit_from_handler);
        say_ready(ready[1]);
        wait_for_flag();
        _exit(1);
    }
    wait_for_ready(ready[0]);
    fflush(stdout);
    kill(receiver, SIGUSR2);
    int status = 0;
    waitpid(receiver, &status, 0);
    expect(WIFEXITED(status) && WEXITSTATUS(status) == HANDLER_EXIT_CODE, "a parent that tells its child to finish gets the child's own exit code");
}

int main(void)
{
    test_handler_in_child();
    test_handler_that_exits();
    test_ignored_signal();
    test_default_action_kills();
    test_ignored_by_default();
    test_child_signals_parent();
    test_signal_to_a_reaped_child();
    test_sibling_pair_like_rsync();
    printf("failures: %d\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
