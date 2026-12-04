/*
 * File: tests/corpus/ctrl_c/ctrl_c.c
 * Purpose: What a program does when the user presses Ctrl-C: run its SIGINT handler, ignore it, or die with the default action
 * Author: Akilesh
 * Date: 2026-12-04
 *
 * Usage: ctrl_c handler | ignore | default | read. It prints "ready", then waits. tools/ctrlc_check.py starts it in its own console,
 * waits for "ready" and sends Ctrl-C. Run without a console event, a mode ends by itself after a timeout and says so.
 */

#define _GNU_SOURCE
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define WAIT_SECONDS 8

static volatile sig_atomic_t g_got;

static void on_interrupt(int number)
{
    (void)number;
    g_got = 1;
}

static void install(void (*handler)(int))
{
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = handler;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, NULL);
}

static void say(const char *text)
{
    printf("%s\n", text);
    fflush(stdout);
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "handler";
    if (strcmp(mode, "ignore") == 0) {
        install(SIG_IGN);
    } else if (strcmp(mode, "default") != 0) {
        install(on_interrupt);
    }
    say("ready");
    if (strcmp(mode, "read") == 0) {
        char byte;
        ssize_t got = read(0, &byte, 1);
        say(got < 0 && g_got ? "read interrupted by SIGINT" : "read ended some other way");
        return 0;
    }
    unsigned left = sleep(WAIT_SECONDS);
    if (strcmp(mode, "ignore") == 0) {
        say(left == 0 ? "ignored it" : "was interrupted");
    } else {
        say(g_got && left > 0 ? "handler ran and sleep was interrupted" : "no signal arrived");
    }
    return 0;
}
