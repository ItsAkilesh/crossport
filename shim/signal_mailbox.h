/*
 * File: shim/signal_mailbox.h
 * Purpose: Signals between a process and the processes it forked: a pipe per process that carries signal numbers
 * Author: Akilesh
 * Date: 2026-12-04
 */

#ifndef CROSSPORT_SIGNAL_MAILBOX_H
#define CROSSPORT_SIGNAL_MAILBOX_H

#include "internal.h"

/* Result of shim_mailbox_send. */
enum MailboxResult { MAILBOX_NONE = 0, MAILBOX_SENT = 1, MAILBOX_GONE = -1 };

/*
 * Parent, just before it clones itself and with the fork lock held: makes this process's mailbox if it has none (and
 * starts the thread that reads it), makes the child's mailbox, and leaves the handles the clone must inherit marked
 * inheritable. Returns 0, or -1 when no mailbox could be made (the fork then goes ahead without signals).
 */
int shim_mailbox_stage_fork(void);

/* Parent, after the clone: keeps the child's mailbox for kill and closes the rest. `child_pid` is 0 when the clone failed. */
void shim_mailbox_after_fork_parent(int child_pid);

/* Clone, right after the clone: takes over the staged handles and starts the thread that reads its mailbox. */
void shim_mailbox_enter_child(void);

/*
 * Sends a signal to a process this one can reach: its forked children and its forking parent. MAILBOX_NONE means
 * there is no mailbox for `pid`, MAILBOX_GONE that the process has ended.
 */
int shim_mailbox_send(int pid, int signal_number);

/* Runs the action a signal has in this process: its handler, nothing, or the default (end the process). */
void shim_deliver_signal(int signal_number);

/* What the program has set for a signal: nothing (the default action), SIG_IGN, or a handler. */
enum SignalDisposition { SIGNAL_DEFAULT_ACTION = 0, SIGNAL_IS_IGNORED = 1, SIGNAL_HAS_HANDLER = 2 };
int shim_signal_disposition(int signal_number);

#endif
