/*
 * File: shim/fork.h
 * Purpose: fork support: what a cloned child needs from its parent to start programs, and how process.c reaches it
 * Author: Akilesh
 * Date: 2026-12-04
 */

#ifndef CROSSPORT_FORK_H
#define CROSSPORT_FORK_H

#include "process.h"

/* Non-zero in a process made by fork (a copy-on-write clone that Windows has not registered with its subsystem). */
int shim_fork_is_child(void);

/* The process id getppid reports: the forking parent in a forked child, else 1. */
int shim_fork_parent_pid(void);

/*
 * Asks the forking parent to start a program for this clone and hand back the process. `handles` are inheritable
 * handles of this process for the child's standard streams. Returns 0, or a Win32 error code; on success `info`
 * holds a process handle valid in this process (hThread is NULL).
 */
DWORD shim_fork_proxy_start(const wchar_t *application, wchar_t *command_line, const wchar_t *environment,
                            HANDLE handles[3], PROCESS_INFORMATION *info);

/* Starts a program in this process, or through the parent when this process is a clone. Returns 0 or a Win32 error. */
DWORD shim_process_create(const wchar_t *application, wchar_t *command_line, const wchar_t *environment,
                          HANDLE handles[3], PROCESS_INFORMATION *info);

/* The same, always in this process (CreateProcess). */
DWORD shim_process_create_local(const wchar_t *application, wchar_t *command_line, const wchar_t *environment,
                                HANDLE handles[3], PROCESS_INFORMATION *info);

/* Called in the clone, right after the clone: it now starts programs through its parent over these pipe ends. */
void shim_fork_enter_child(int parent_pid, HANDLE request_out, HANDLE reply_in);

/* Starts the thread that serves a clone's requests. Owns `requests`, `replies` and `child` from here on, even on
 * failure. Returns 1 if the thread runs, else 0. */
int shim_fork_start_service(HANDLE requests, HANDLE replies, HANDLE child);

/* Starts a thread the loader does not announce to the DLLs (see fork_proxy.c). Returns its handle, or NULL. */
HANDLE shim_create_quiet_thread(LPTHREAD_START_ROUTINE start, void *argument);

/* CreatePipe, except in a forked child, where it would fail (see fork.c). Same contract as CreatePipe. */
BOOL shim_create_pipe(HANDLE *read_end, HANDLE *write_end, SECURITY_ATTRIBUTES *attributes, DWORD size);

/* Adds a started process to the table waitpid reads. Returns 0, or -1 with errno set. */
int shim_process_adopt(int pid, HANDLE process);

/* Forgets every child: a forked child has none of its parent's. */
void shim_process_forget_children(void);

#endif
