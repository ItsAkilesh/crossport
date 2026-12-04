/*
 * File: shim/signal_mask.h
 * Purpose: Signal masks and pending signals: which signals are held back, and the delivery of those released later
 * Author: Akilesh
 * Date: 2026-12-04
 */

#ifndef CROSSPORT_SIGNAL_MASK_H
#define CROSSPORT_SIGNAL_MASK_H

#include "libc_abi.h"

#define SIGNAL_MAX 64
#define SIGNAL_KILL 9
#define SIGNAL_STOP 19

static inline uint64_t shim_signal_bit(int signal_number)
{
    return (uint64_t)1 << (signal_number - 1);
}

/*
 * A mask belongs to a thread. A signal that arrives from outside (a timer, another process) is handled as if the program's main
 * thread received it, so `for_process` selects the main thread's mask; otherwise the calling thread's mask is used.
 */
int shim_mask_is_blocked(int signal_number, int for_process);
void shim_mask_set_pending(int signal_number);

/* Adds bits to the mask while a handler runs and returns the ones that were not set before; shim_mask_leave removes them again. */
uint64_t shim_mask_enter(uint64_t bits, int for_process);
void shim_mask_leave(uint64_t added, int for_process);

/* Runs the handlers of pending signals that the mask no longer holds back and returns how many ran. */
int shim_mask_flush_pending(int for_process);

/* A forked child starts with no pending signals and its parent's mask. */
void shim_mask_reset_after_fork(void);

/* Implemented in signal.c: runs the action of a signal that is not blocked. */
void shim_signal_perform(int signal_number, int for_process);

#endif
