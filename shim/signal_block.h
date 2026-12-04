/*
 * File: shim/signal_block.h
 * Purpose: Lets a signal handler that runs on a helper thread interrupt a blocking call in the program's main thread (EINTR)
 * Author: Akilesh
 * Date: 2026-12-04
 */

#ifndef CROSSPORT_SIGNAL_BLOCK_H
#define CROSSPORT_SIGNAL_BLOCK_H

#include "libc_abi.h"

/* What a handler does to the call it interrupts: sleeping calls always fail with EINTR; reads and waits restart when the handler has SA_RESTART. */
typedef enum { BLOCK_NEVER_RESTART = 0, BLOCK_RESTARTABLE = 1 } BlockKind;

/* On the program's main thread, early; again in a forked child, whose forking thread is its main thread. */
void shim_block_init_main_thread(void);

int shim_block_is_main_thread(void);

/* Brackets a blocking call. Only the main thread is ever interrupted, so other threads pass through untouched. */
void shim_block_begin(BlockKind kind);

/* Returns 1 when a handler interrupted the call since shim_block_begin. */
int shim_block_end(void);

/* An event that becomes signalled when the call is interrupted, or NULL on a thread that cannot be interrupted. */
HANDLE shim_block_event(void);

/* True once the current call has been interrupted (read it after a wait that included shim_block_event). */
int shim_block_is_interrupted(void);

/* Called after a handler returned on another thread: interrupts the main thread's blocking call when the handler's flags allow it. */
void shim_block_interrupt(int action_flags);

/* Begins a blocking region (shim_block_begin) and waits for a handle, the timeout or an interrupt. Returns the Win32 wait result; the caller then calls shim_block_end. */
DWORD shim_block_wait(const HANDLE *handles, DWORD count, DWORD timeout_ms, BlockKind kind);

#endif
