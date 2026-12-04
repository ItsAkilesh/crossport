/*
 * File: shim/signal.c
 * Purpose: Signal handler registration, raise, and the action a signal has when it is delivered
 * Author: Akilesh
 * Date: 2026-12-04
 *
 * raise() runs the handler in the calling thread. A signal from a timer or from a forked parent or child arrives on a helper
 * thread (signal_mailbox.c), which runs the handler as if the main thread received it: the main thread's mask applies, the
 * action's own mask and the signal are held back while the handler runs (unless SA_NODEFER), SA_RESETHAND restores the default
 * first, and when the handler returns it interrupts a blocking call in the main thread (signal_block.c). Blocked signals wait in
 * signal_mask.c. Signals from the console (Ctrl-C) come through signal_console.c.
 */

#include <string.h>

#include "signal_block.h"
#include "signal_mailbox.h"
#include "signal_mask.h"

#define SIGNAL_COUNT 65
#define SIGNAL_CHILD 17
#define SIGNAL_CONTINUE 18
#define SIGNAL_URGENT 23
#define SIGNAL_WINDOW_CHANGE 28
#define KILLED_BY_SIGNAL_BASE 128u
#define SIG_DEFAULT ((uintptr_t)0)
#define SIG_IGNORED ((uintptr_t)1)
#define SIG_ERROR ((uintptr_t)-1)
#define SIGSET_BYTES 128
#define SA_RESTART_FLAG 0x10000000
#define SA_NODEFER_FLAG 0x40000000
#define SA_RESETHAND_FLAG ((int)0x80000000)

typedef void (SYSV *Handler)(int);

/* Linux struct sigaction on x86-64: handler, 128-byte mask, flags, restorer. */
typedef struct {
    uintptr_t handler;
    uint8_t mask[SIGSET_BYTES];
    int flags;
    void *restorer;
} Sigaction;

typedef struct {
    uintptr_t handler;
    uint64_t mask;
    int flags;
} Registered;

static Registered g_actions[SIGNAL_COUNT];

static int is_valid(int signal_number)
{
    return signal_number > 0 && signal_number < SIGNAL_COUNT && signal_number != SIGNAL_KILL && signal_number != SIGNAL_STOP;
}

/* signal(): glibc gives it BSD semantics, so a handler restarts the calls it interrupts. */
LIBC_FN uintptr_t sysv_signal(int signal_number, uintptr_t handler)
{
    if (!is_valid(signal_number)) {
        shim_set_errno(LINUX_EINVAL);
        return SIG_ERROR;
    }
    uintptr_t previous = g_actions[signal_number].handler;
    g_actions[signal_number] = (Registered){.handler = handler, .mask = 0, .flags = SA_RESTART_FLAG};
    return previous;
}

LIBC_FN int sysv_sigaction(int signal_number, const Sigaction *action, Sigaction *previous)
{
    if (!is_valid(signal_number)) {
        return shim_fail(LINUX_EINVAL);
    }
    Registered old = g_actions[signal_number];
    if (action != NULL) {
        Registered wanted = {.handler = action->handler, .flags = action->flags};
        memcpy(&wanted.mask, action->mask, sizeof(wanted.mask));
        g_actions[signal_number] = wanted;
    }
    if (previous != NULL) {
        ZeroMemory(previous, sizeof(*previous));
        previous->handler = old.handler;
        memcpy(previous->mask, &old.mask, sizeof(old.mask));
        previous->flags = old.flags;
    }
    return 0;
}

LIBC_FN int sysv_sigemptyset(void *set)
{
    ZeroMemory(set, SIGSET_BYTES);
    return 0;
}

LIBC_FN int sysv_sigfillset(void *set)
{
    FillMemory(set, SIGSET_BYTES, 0xFF);
    return 0;
}

LIBC_FN int sysv_sigaddset(void *set, int signal_number)
{
    if (signal_number < 1 || signal_number > SIGNAL_MAX) {
        return shim_fail(LINUX_EINVAL);
    }
    ((uint8_t *)set)[(signal_number - 1) / 8] |= (uint8_t)(1u << ((signal_number - 1) % 8));
    return 0;
}

/* A signal whose default action leaves the process running. */
static int is_ignored_by_default(int signal_number)
{
    return signal_number == SIGNAL_CHILD || signal_number == SIGNAL_CONTINUE || signal_number == SIGNAL_URGENT ||
           signal_number == SIGNAL_WINDOW_CHANGE;
}

/*
 * Runs the handler of a signal that is not blocked: the main thread's mask is extended while it runs, then the signals that
 * arrived meanwhile and are no longer held back are delivered. The default action of a fatal signal ends the process with the
 * status a shell reports for a process killed by it (128 plus the signal number, which is 134 for SIGABRT).
 */
void shim_signal_perform(int signal_number, int for_process)
{
    Registered action = g_actions[signal_number];
    if (action.handler == SIG_IGNORED) {
        return;
    }
    if (action.handler == SIG_DEFAULT) {
        if (!is_ignored_by_default(signal_number)) {
            ExitProcess(KILLED_BY_SIGNAL_BASE + (UINT)signal_number);
        }
        return;
    }
    if (action.flags & SA_RESETHAND_FLAG) {
        g_actions[signal_number] = (Registered){0};
    }
    uint64_t held = action.mask | ((action.flags & SA_NODEFER_FLAG) ? 0 : shim_signal_bit(signal_number));
    uint64_t added = shim_mask_enter(held, for_process);
    ((Handler)action.handler)(signal_number);
    shim_mask_leave(added, for_process);
    if (for_process) {
        shim_block_interrupt(action.flags);
    }
    shim_mask_flush_pending(for_process);
}

static void deliver(int signal_number, int for_process)
{
    if (shim_mask_is_blocked(signal_number, for_process)) {
        shim_mask_set_pending(signal_number);
        return;
    }
    shim_signal_perform(signal_number, for_process);
}

/* Runs the registered handler in the calling thread, ignores the signal, or applies the default. */
LIBC_FN int sysv_raise(int signal_number)
{
    if (signal_number < 1 || signal_number > SIGNAL_MAX) {
        return shim_fail(LINUX_EINVAL);
    }
    deliver(signal_number, 0);
    return 0;
}

int shim_signal_disposition(int signal_number)
{
    if (signal_number < 1 || signal_number > SIGNAL_MAX) {
        return SIGNAL_DEFAULT_ACTION;
    }
    uintptr_t handler = g_actions[signal_number].handler;
    return handler == SIG_DEFAULT ? SIGNAL_DEFAULT_ACTION : (handler == SIG_IGNORED ? SIGNAL_IS_IGNORED : SIGNAL_HAS_HANDLER);
}

/* A signal that did not come from this thread (a timer, or another process through the mailbox). */
void shim_deliver_signal(int signal_number)
{
    if (signal_number >= 1 && signal_number <= SIGNAL_MAX) {
        deliver(signal_number, 1);
    }
}
