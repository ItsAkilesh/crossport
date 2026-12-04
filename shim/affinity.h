/*
 * File: shim/affinity.h
 * Purpose: The affinity calls shared by the library functions and the raw system call
 * Author: Akilesh
 * Date: 2026-12-04
 */

#ifndef CROSSPORT_AFFINITY_H
#define CROSSPORT_AFFINITY_H

#include <stddef.h>
#include <stdint.h>

/* Return the byte count written (get) or 0 (set), or -1 with errno set. */
int64_t shim_affinity_get(int pid, size_t size, void *set);
int64_t shim_affinity_set(int pid, size_t size, const void *set);

#endif
