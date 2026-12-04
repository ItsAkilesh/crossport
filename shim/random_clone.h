/*
 * File: shim/random_clone.h
 * Purpose: Random bytes in a forked child, which cannot call the system generator
 * Author: Akilesh
 * Date: 2026-12-04
 */

#ifndef CROSSPORT_RANDOM_CLONE_H
#define CROSSPORT_RANDOM_CLONE_H

#include "internal.h"

/* Parent, just before it clones itself: draws the seed the child will use. */
void shim_random_prepare_fork(void);

/* Parent, after the clone (either outcome): wipes the seed. */
void shim_random_after_fork_parent(void);

/* Clone, right after the clone: starts its generator from the seed the parent drew. */
void shim_random_enter_child(void);

/* Fills `buffer` from the clone's generator. Returns 0, or -1 with errno set when the clone has no seed. */
int shim_random_clone_fill(void *buffer, size_t count);

#endif
