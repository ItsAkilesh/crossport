/*
 * File: shim/signal_mailbox.c
 * Purpose: Signals between a process and the processes it forked, delivered through a pipe per process
 * Author: Akilesh
 * Date: 2026-12-04
 *
 * Windows has no kill that runs a handler in another process, and a clone made by fork cannot open named objects, so
 * the mailbox is a pair of anonymous pipe ends that the clone inherits. Each process that forks owns one pipe; its
 * thread reads signal numbers from it and runs the action. The parent keeps the write end of each child's pipe, and
 * each child holds the write end of its parent's pipe, so a parent and its children can signal each other (rsync's
 * generator signals its receiver this way). A process outside that family has no mailbox and kill falls back to ending
 * it. The handler runs on the reader thread, as a timer's does, never as an APC (see the red-zone decision in DESIGN).
 */

#include <string.h>

#include "fork.h"
#include "signal_block.h"
#include "signal_mailbox.h"
#include "signal_mask.h"
#include "threads.h"

#define MAX_MAILBOXES 64
#define SIGNAL_SIGKILL 9
#define SIGNAL_LIMIT 65

typedef struct {
    int pid;
    HANDLE write_end;
} ChildMailbox;

/* The handles a clone takes over, written by the parent before the clone so the copy of memory carries them over. */
typedef struct {
    HANDLE child_read;
    HANDLE child_write;
    int is_ready;
} Staged;

static SRWLOCK g_mailbox_lock = SRWLOCK_INIT;
static HANDLE g_own_read = INVALID_HANDLE_VALUE;
static HANDLE g_own_write = INVALID_HANDLE_VALUE;
static HANDLE g_parent_write = INVALID_HANDLE_VALUE;
static ChildMailbox g_children[MAX_MAILBOXES];
static Staged g_staged = {INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE, 0};

static int is_open(HANDLE handle)
{
    return handle != INVALID_HANDLE_VALUE && handle != NULL;
}

static void close_if_open(HANDLE *handle)
{
    if (is_open(*handle)) {
        CloseHandle(*handle);
    }
    *handle = INVALID_HANDLE_VALUE;
}

/* Reads signal numbers until the pipe closes or fails, which happens only when the process is ending. */
static void *SYSV read_mailbox(void *argument)
{
    HANDLE pipe = (HANDLE)argument;
    uint8_t signal_number = 0;
    DWORD read = 0;
    while (ReadFile(pipe, &signal_number, 1, &read, NULL) && read == 1) {
        if (signal_number > 0 && signal_number < SIGNAL_LIMIT) {
            shim_deliver_signal(signal_number);
        }
    }
    return NULL;
}

static void start_reader(void)
{
    if (!shim_thread_start_quiet(read_mailbox, g_own_read)) {
        close_if_open(&g_own_read);
        close_if_open(&g_own_write);
    }
}

/* Makes this process's own mailbox and starts its reader. Returns 1 when it exists afterwards. */
static int ensure_own_mailbox(void)
{
    if (is_open(g_own_read)) {
        return 1;
    }
    SECURITY_ATTRIBUTES private_ends = {.nLength = sizeof(private_ends), .bInheritHandle = FALSE};
    if (!shim_create_pipe(&g_own_read, &g_own_write, &private_ends, 0)) {
        g_own_read = g_own_write = INVALID_HANDLE_VALUE;
        return 0;
    }
    start_reader();
    return is_open(g_own_read);
}

int shim_mailbox_stage_fork(void)
{
    SECURITY_ATTRIBUTES inherit = {.nLength = sizeof(inherit), .bInheritHandle = TRUE};
    int is_staged = 0;
    AcquireSRWLockExclusive(&g_mailbox_lock);
    if (ensure_own_mailbox() && shim_create_pipe(&g_staged.child_read, &g_staged.child_write, &inherit, 0)) {
        SetHandleInformation(g_own_write, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
        g_staged.is_ready = 1;
        is_staged = 1;
    } else {
        g_staged = (Staged){INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE, 0};
    }
    ReleaseSRWLockExclusive(&g_mailbox_lock);
    return is_staged ? 0 : -1;
}

/* Keeps the child's write end in the first free slot; closes it when the table is full. */
static void remember_child(int pid, HANDLE write_end)
{
    for (size_t i = 0; i < MAX_MAILBOXES; i++) {
        if (g_children[i].pid == 0) {
            g_children[i] = (ChildMailbox){.pid = pid, .write_end = write_end};
            return;
        }
    }
    CloseHandle(write_end);
}

void shim_mailbox_after_fork_parent(int child_pid)
{
    AcquireSRWLockExclusive(&g_mailbox_lock);
    if (is_open(g_own_write)) {
        SetHandleInformation(g_own_write, HANDLE_FLAG_INHERIT, 0);
    }
    close_if_open(&g_staged.child_read);
    if (child_pid > 0 && is_open(g_staged.child_write)) {
        SetHandleInformation(g_staged.child_write, HANDLE_FLAG_INHERIT, 0);
        remember_child(child_pid, g_staged.child_write);
        g_staged.child_write = INVALID_HANDLE_VALUE;
    }
    close_if_open(&g_staged.child_write);
    ReleaseSRWLockExclusive(&g_mailbox_lock);
}

void shim_mailbox_enter_child(void)
{
    shim_block_init_main_thread();
    shim_mask_reset_after_fork();
    InitializeSRWLock(&g_mailbox_lock);
    memset(g_children, 0, sizeof(g_children));
    int is_ready = g_staged.is_ready;
    g_parent_write = is_ready ? g_own_write : INVALID_HANDLE_VALUE;
    g_own_read = is_ready ? g_staged.child_read : INVALID_HANDLE_VALUE;
    g_own_write = is_ready ? g_staged.child_write : INVALID_HANDLE_VALUE;
    g_staged = (Staged){INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE, 0};
    if (!is_ready) {
        return;
    }
    SetHandleInformation(g_parent_write, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(g_own_write, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(g_own_read, HANDLE_FLAG_INHERIT, 0);
    start_reader();
}

/* The write end for `pid`: the forking parent's, or a child's. Caller holds the lock. */
static HANDLE find_write_end(int pid)
{
    if (pid == shim_fork_parent_pid() && is_open(g_parent_write)) {
        return g_parent_write;
    }
    for (size_t i = 0; i < MAX_MAILBOXES; i++) {
        if (g_children[i].pid == pid) {
            return g_children[i].write_end;
        }
    }
    return INVALID_HANDLE_VALUE;
}

int shim_mailbox_send(int pid, int signal_number)
{
    uint8_t byte = (uint8_t)signal_number;
    DWORD written = 0;
    int result = MAILBOX_NONE;
    if (signal_number == SIGNAL_SIGKILL || signal_number <= 0 || signal_number >= SIGNAL_LIMIT) {
        return MAILBOX_NONE;
    }
    AcquireSRWLockShared(&g_mailbox_lock);
    HANDLE write_end = find_write_end(pid);
    if (is_open(write_end)) {
        result = WriteFile(write_end, &byte, 1, &written, NULL) && written == 1 ? MAILBOX_SENT : MAILBOX_GONE;
    }
    ReleaseSRWLockShared(&g_mailbox_lock);
    return result;
}
