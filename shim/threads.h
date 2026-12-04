/*
 * File: shim/threads.h
 * Purpose: Internal interface of the pthread layer: what startup and thread teardown need from it
 * Author: Akilesh
 * Date: 2026-12-04
 */

#ifndef CROSSPORT_THREADS_H
#define CROSSPORT_THREADS_H

#include "internal.h"

/* Registers the calling (main) thread so pthread_self works. Call after tls_init. */
void threads_init_main(void);

/* Runs key destructors for the calling thread and frees its key storage. */
void keys_run_destructors(void);

/* Starts a detached thread with the thread-local state guest code needs, skipping the loader's per-DLL thread
 * notifications (safe in a forked clone). Returns 1 if it runs, else 0. */
int shim_thread_start_quiet(void *(SYSV *start)(void *), void *argument);

#endif
