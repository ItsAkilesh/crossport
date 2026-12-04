/*
 * File: shim/fork.c
 * Purpose: fork and vfork as a copy-on-write clone of the process (ntdll RtlCloneUserProcess)
 * Author: Akilesh
 * Date: 2026-12-04
 *
 * Windows has no fork, but the NT kernel can clone a process: the child gets a copy-on-write copy of the whole
 * address space (heap, stacks, thread-local slots, every loaded DLL's data) and, with the right flag, the
 * inheritable handles, and it starts as a copy of the calling thread. The clone is not registered with the Win32
 * subsystem server, so CreateProcess crashes in it. The clone therefore starts programs through its parent
 * (shim_fork_proxy_start): the parent keeps one service thread per child that creates the process and duplicates
 * the process handle back. Everything else (files, pipes, threads, ExitProcess, memory) works in the clone.
 */

#include <string.h>

#include "fork.h"
#include "random_clone.h"
#include "signal_mailbox.h"
#include "time_internal.h"

#define STATUS_PROCESS_CLONED_CODE 0x129
#define CLONE_INHERIT_HANDLES 0x2
#define CLONE_INFO_LENGTH 0x68

/* ntdll RTL_USER_PROCESS_INFORMATION: a length, two handles, a client id and a 0x40 byte image description. */
typedef struct {
    ULONG length;
    HANDLE process;
    HANDLE thread;
    HANDLE process_id;
    HANDLE thread_id;
    char image[0x40];
} CloneInfo;

typedef LONG(NTAPI *CloneFunction)(ULONG flags, void *process_security, void *thread_security, void *debug_port,
                                   CloneInfo *info);

static SRWLOCK g_fork_lock = SRWLOCK_INIT;

/* Handles a stream, event or socket descriptor owns; the descriptor's own handle comes first. */
static size_t descriptor_handles(int fd, HANDLE out[3])
{
    size_t count = 0;
    HANDLE handle = shim_fd_handle(fd);
    if (handle == INVALID_HANDLE_VALUE) {
        return 0;
    }
    FdKind kind = shim_fd_kind(fd);
    void *state = shim_fd_state(fd);
    out[count++] = handle;
    if (kind == FD_KIND_EVENT && state != NULL) {
        out[count++] = ((EventState *)state)->event;
    } else if (kind == FD_KIND_TIMER && state != NULL) {
        out[count++] = ((TimerState *)state)->timer;
    } else if (kind == FD_KIND_SOCKET && state != NULL) {
        out[count++] = (HANDLE)((SocketState *)state)->socket;
        out[count++] = ((SocketState *)state)->event;
    }
    return count;
}

/* Makes every descriptor's handles inheritable for the clone, remembering which were not (bit i: handle i). */
static void make_inheritable(uint8_t was_private[SHIM_MAX_FDS])
{
    int saved_errno = *shim_errno_ptr();
    for (int fd = 0; fd < SHIM_MAX_FDS; fd++) {
        HANDLE handles[3];
        size_t count = descriptor_handles(fd, handles);
        was_private[fd] = 0;
        for (size_t i = 0; i < count; i++) {
            DWORD flags = 0;
            if (handles[i] != NULL && GetHandleInformation(handles[i], &flags) && (flags & HANDLE_FLAG_INHERIT) == 0 &&
                SetHandleInformation(handles[i], HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT)) {
                was_private[fd] |= (uint8_t)(1u << i);
            }
        }
    }
    shim_set_errno(saved_errno);
}

static void restore_private(const uint8_t was_private[SHIM_MAX_FDS])
{
    int saved_errno = *shim_errno_ptr();
    for (int fd = 0; fd < SHIM_MAX_FDS; fd++) {
        HANDLE handles[3];
        size_t count = was_private[fd] != 0 ? descriptor_handles(fd, handles) : 0;
        for (size_t i = 0; i < count; i++) {
            if ((was_private[fd] & (1u << i)) != 0 && handles[i] != NULL) {
                SetHandleInformation(handles[i], HANDLE_FLAG_INHERIT, 0);
            }
        }
    }
    shim_set_errno(saved_errno);
}

/* In the clone: it starts programs through its parent, and has none of the parent's children. */
static void become_child(int parent_pid, HANDLE request_out, HANDLE reply_in)
{
    shim_fork_enter_child(parent_pid, request_out, reply_in);
    shim_mailbox_enter_child();
    shim_random_enter_child();
    ReleaseSRWLockExclusive(&g_fork_lock);
    shim_process_forget_children();
}

/* Clones this process; returns 0 in the clone, the new process id in the parent, -1 on failure. The parent's
 * service-side pipe ends (`requests`, `replies`) are always taken over or closed here. */
static int clone_process(HANDLE request_out, HANDLE reply_in, HANDLE requests, HANDLE replies)
{
    CloneFunction clone = (CloneFunction)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlCloneUserProcess");
    CloneInfo info = {.length = CLONE_INFO_LENGTH};
    int parent_pid = (int)GetCurrentProcessId();
    uint8_t was_private[SHIM_MAX_FDS];
    if (clone == NULL) {
        CloseHandle(requests);
        CloseHandle(replies);
        return shim_fail(LINUX_ENOSYS);
    }
    make_inheritable(was_private);
    LONG status = clone(CLONE_INHERIT_HANDLES, NULL, NULL, NULL, &info);
    if (status == STATUS_PROCESS_CLONED_CODE) {
        become_child(parent_pid, request_out, reply_in);
        return 0;
    }
    restore_private(was_private);
    if (status != 0) {
        CloseHandle(requests);
        CloseHandle(replies);
        return shim_fail(LINUX_EAGAIN);
    }
    CloseHandle(info.thread);
    HANDLE copy = NULL;
    int pid = (int)(uintptr_t)info.process_id;
    if (!DuplicateHandle(GetCurrentProcess(), info.process, GetCurrentProcess(), &copy, PROCESS_DUP_HANDLE, FALSE, 0) ||
        !shim_fork_start_service(requests, replies, copy) || shim_process_adopt(pid, info.process) != 0) {
        TerminateProcess(info.process, 1);
        CloseHandle(info.process);
        return shim_fail(LINUX_EAGAIN);
    }
    return pid;
}

LIBC_FN int sysv_fork(void)
{
    SECURITY_ATTRIBUTES inherit = {.nLength = sizeof(inherit), .bInheritHandle = TRUE};
    HANDLE requests_read, requests_write, replies_read, replies_write;
    if (!shim_create_pipe(&requests_read, &requests_write, &inherit, 0)) {
        return shim_fail(LINUX_EAGAIN);
    }
    if (!shim_create_pipe(&replies_read, &replies_write, &inherit, 0)) {
        CloseHandle(requests_read);
        CloseHandle(requests_write);
        return shim_fail(LINUX_EAGAIN);
    }
    SetHandleInformation(requests_read, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(replies_write, HANDLE_FLAG_INHERIT, 0);
    shim_zone_prime();
    AcquireSRWLockExclusive(&g_fork_lock);
    shim_mailbox_stage_fork();
    shim_random_prepare_fork();
    int result = clone_process(requests_write, replies_read, requests_read, replies_write);
    if (result != 0) {
        shim_mailbox_after_fork_parent(result > 0 ? result : 0);
        shim_random_after_fork_parent();
        ReleaseSRWLockExclusive(&g_fork_lock);
        CloseHandle(requests_write);
        CloseHandle(replies_read);
    }
    return result;
}

/* The child shares nothing with its parent here, which POSIX allows: vfork's child may only exec or _exit. */
LIBC_FN int sysv_vfork(void)
{
    return sysv_fork();
}

