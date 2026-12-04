/*
 * File: shim/signal_console.c
 * Purpose: Signals that come from the console: Ctrl-C, Ctrl-Break, closing the window, logoff and shutdown
 * Author: Akilesh
 * Date: 2026-12-04
 *
 * Windows calls the control handler on a thread it makes, which has none of the state translated code expects. The handler therefore
 * only decides: a signal with the default action ends the process at once with the status a shell reports for a process killed by it
 * (130 for Ctrl-C), a signal that is ignored is swallowed, and a signal with a handler is passed to a thread the shim made, which
 * runs the handler as for any signal from outside (signal.c).
 */

#include "libc_abi.h"
#include "signal_console.h"
#include "signal_mailbox.h"
#include "threads.h"

enum { SIGNAL_HANGUP = 1, SIGNAL_INTERRUPT = 2, SIGNAL_QUIT = 3, SIGNAL_TERMINATE = 15 };
#define KILLED_BY_SIGNAL_BASE 128u

static int signal_for_event(DWORD event)
{
    switch (event) {
    case CTRL_C_EVENT:
        return SIGNAL_INTERRUPT;
    case CTRL_BREAK_EVENT:
        return SIGNAL_QUIT;
    case CTRL_CLOSE_EVENT:
        return SIGNAL_HANGUP;
    case CTRL_LOGOFF_EVENT:
    case CTRL_SHUTDOWN_EVENT:
        return SIGNAL_TERMINATE;
    default:
        return 0;
    }
}

static void *SYSV deliver_on_shim_thread(void *argument)
{
    shim_deliver_signal((int)(intptr_t)argument);
    return NULL;
}

static BOOL WINAPI on_console_event(DWORD event)
{
    int number = signal_for_event(event);
    if (number == 0) {
        return FALSE;
    }
    switch (shim_signal_disposition(number)) {
    case SIGNAL_DEFAULT_ACTION:
        ExitProcess(KILLED_BY_SIGNAL_BASE + (UINT)number);
        return TRUE;
    case SIGNAL_IS_IGNORED:
        return TRUE;
    default:
        return shim_thread_start_quiet(deliver_on_shim_thread, (void *)(intptr_t)number) ? TRUE : FALSE;
    }
}

void shim_console_signals_install(void)
{
    SetConsoleCtrlHandler(on_console_event, TRUE);
}
