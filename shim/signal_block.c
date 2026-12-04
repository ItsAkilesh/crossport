/*
 * File: shim/signal_block.c
 * Purpose: Lets a signal handler that runs on a helper thread interrupt a blocking call in the program's main thread (EINTR)
 * Author: Akilesh
 * Date: 2026-12-04
 *
 * A handler for a signal from a timer or another process runs on a helper thread (signal.c). Linux runs it in a thread of the
 * program and fails the call that thread is blocked in with EINTR. Here a blocking call in the main thread marks itself with
 * shim_block_begin and waits on shim_block_event too; when a handler finishes, shim_block_interrupt signals that event and
 * cancels a synchronous read that is in progress. The interrupt is only recorded while a call is blocked, so a signal that
 * arrives between two calls does not spoil the next one.
 */

#include "signal_block.h"

#define SA_RESTART_FLAG 0x10000000

static volatile LONG g_main_thread_id;
static HANDLE g_main_thread = NULL;
static HANDLE g_event = NULL;
static volatile LONG g_is_blocked;
static volatile LONG g_is_interrupted;
static volatile LONG g_kind;

void shim_block_init_main_thread(void)
{
    g_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_main_thread = NULL;
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_main_thread, THREAD_ALL_ACCESS, FALSE, 0);
    g_is_blocked = 0;
    g_is_interrupted = 0;
    InterlockedExchange(&g_main_thread_id, (LONG)GetCurrentThreadId());
}

int shim_block_is_main_thread(void)
{
    return g_event != NULL && (LONG)GetCurrentThreadId() == g_main_thread_id;
}

void shim_block_begin(BlockKind kind)
{
    if (!shim_block_is_main_thread()) {
        return;
    }
    ResetEvent(g_event);
    InterlockedExchange(&g_is_interrupted, 0);
    InterlockedExchange(&g_kind, (LONG)kind);
    InterlockedExchange(&g_is_blocked, 1);
}

int shim_block_end(void)
{
    if (!shim_block_is_main_thread()) {
        return 0;
    }
    InterlockedExchange(&g_is_blocked, 0);
    int was_interrupted = g_is_interrupted != 0;
    InterlockedExchange(&g_is_interrupted, 0);
    ResetEvent(g_event);
    return was_interrupted;
}

HANDLE shim_block_event(void)
{
    return shim_block_is_main_thread() ? g_event : NULL;
}

int shim_block_is_interrupted(void)
{
    return g_is_interrupted != 0;
}

void shim_block_interrupt(int action_flags)
{
    int is_restarted = g_kind == BLOCK_RESTARTABLE && (action_flags & SA_RESTART_FLAG) != 0;
    if (g_event == NULL || !g_is_blocked || is_restarted) {
        return;
    }
    InterlockedExchange(&g_is_interrupted, 1);
    SetEvent(g_event);
    if (g_main_thread != NULL) {
        CancelSynchronousIo(g_main_thread);
    }
}

DWORD shim_block_wait(const HANDLE *handles, DWORD count, DWORD timeout_ms, BlockKind kind)
{
    HANDLE all[MAXIMUM_WAIT_OBJECTS];
    DWORD total = count < MAXIMUM_WAIT_OBJECTS - 1 ? count : MAXIMUM_WAIT_OBJECTS - 1;
    for (DWORD i = 0; i < total; i++) {
        all[i] = handles[i];
    }
    shim_block_begin(kind);
    HANDLE event = shim_block_event();
    if (event != NULL) {
        all[total++] = event;
    }
    DWORD result = total == 0 ? (Sleep(timeout_ms), WAIT_TIMEOUT) : WaitForMultipleObjects(total, all, FALSE, timeout_ms);
    return result;
}
