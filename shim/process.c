/*
 * File: shim/process.c
 * Purpose: Start child processes on Windows: standard handle redirection, the child table, waiting and terminating
 * Author: Akilesh
 * Date: 2026-12-04
 *
 * The spawn family maps onto CreateProcess; only descriptors 0, 1 and 2 can be given to a program it starts.
 * A forked child cannot call CreateProcess, so it starts programs through its parent (fork.c).
 */

#include <string.h>

#include "fork.h"
#include "signal_block.h"

#define MAX_CHILDREN 256
#define SIGNAL_SEGV 11
#define SIGNAL_INT 2
#define STATUS_EXIT_SHIFT 8
#define STATUS_CODE_MASK 0xff
#define EXIT_KILLED_BASE 128

typedef struct {
    int pid;
    HANDLE process;
    int killed_by; /* signal number when shim_process_kill ended it, else 0 */
    int signaled;  /* signal number last sent through its mailbox, else 0 */
} Child;

static Child g_children[MAX_CHILDREN];
static SRWLOCK g_lock = SRWLOCK_INIT;

static int remember(int pid, HANDLE process)
{
    int is_stored = 0;
    AcquireSRWLockExclusive(&g_lock);
    for (size_t i = 0; i < MAX_CHILDREN && !is_stored; i++) {
        if (g_children[i].pid == 0) {
            g_children[i] = (Child){.pid = pid, .process = process};
            is_stored = 1;
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
    return is_stored;
}

void shim_process_note_signal(int pid, int signal_number)
{
    AcquireSRWLockExclusive(&g_lock);
    for (size_t i = 0; i < MAX_CHILDREN; i++) {
        if (g_children[i].pid == pid) {
            g_children[i].signaled = signal_number;
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
}

static void shim_process_mark_killed(int pid, int signal_number)
{
    AcquireSRWLockExclusive(&g_lock);
    for (size_t i = 0; i < MAX_CHILDREN; i++) {
        if (g_children[i].pid == pid) {
            g_children[i].killed_by = signal_number;
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
}

/* An inheritable copy of what `fd` refers to, or of the NUL device for -1. Returns INVALID_HANDLE_VALUE on failure. */
static HANDLE inheritable(int fd, int is_input)
{
    SECURITY_ATTRIBUTES inherit = {.nLength = sizeof(inherit), .bInheritHandle = TRUE};
    if (fd < 0) {
        return CreateFileW(L"NUL", is_input ? GENERIC_READ : GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    }
    HANDLE source = shim_fd_handle(fd);
    HANDLE copy = INVALID_HANDLE_VALUE;
    if (source == INVALID_HANDLE_VALUE ||
        !DuplicateHandle(GetCurrentProcess(), source, GetCurrentProcess(), &copy, 0, TRUE, DUPLICATE_SAME_ACCESS)) {
        return INVALID_HANDLE_VALUE;
    }
    return copy;
}

DWORD shim_process_create_local(const wchar_t *application, wchar_t *command_line, const wchar_t *environment,
                                HANDLE handles[3], PROCESS_INFORMATION *info)
{
    STARTUPINFOEXW startup = {.StartupInfo = {.cb = sizeof(startup), .dwFlags = STARTF_USESTDHANDLES,
                                              .hStdInput = handles[0], .hStdOutput = handles[1], .hStdError = handles[2]}};
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(NULL, 1, 0, &size);
    startup.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)HeapAlloc(GetProcessHeap(), 0, size);
    if (startup.lpAttributeList == NULL || !InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &size) ||
        !UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles,
                                   3 * sizeof(HANDLE), NULL, NULL)) {
        DWORD error = GetLastError();
        HeapFree(GetProcessHeap(), 0, startup.lpAttributeList);
        return error != 0 ? error : ERROR_NOT_ENOUGH_MEMORY;
    }
    startup.StartupInfo.cb = sizeof(startup);
    DWORD flags = EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT;
    BOOL ok = CreateProcessW(application, command_line, NULL, NULL, TRUE, flags, (LPVOID)environment, NULL,
                             &startup.StartupInfo, info);
    DWORD error = ok ? 0 : GetLastError();
    DeleteProcThreadAttributeList(startup.lpAttributeList);
    HeapFree(GetProcessHeap(), 0, startup.lpAttributeList);
    return error;
}

DWORD shim_process_create(const wchar_t *application, wchar_t *command_line, const wchar_t *environment,
                          HANDLE handles[3], PROCESS_INFORMATION *info)
{
    return shim_fork_is_child() ? shim_fork_proxy_start(application, command_line, environment, handles, info)
                                : shim_process_create_local(application, command_line, environment, handles, info);
}

int shim_process_adopt(int pid, HANDLE process)
{
    return remember(pid, process) ? 0 : shim_fail(LINUX_EAGAIN);
}

void shim_process_forget_children(void)
{
    AcquireSRWLockExclusive(&g_lock);
    memset(g_children, 0, sizeof(g_children));
    ReleaseSRWLockExclusive(&g_lock);
}

int shim_process_start(const wchar_t *application, wchar_t *command_line, const wchar_t *environment,
                       const ChildStreams *streams)
{
    int numbers[3] = {streams->input, streams->output, streams->error};
    HANDLE handles[3];
    for (int i = 0; i < 3; i++) {
        handles[i] = inheritable(numbers[i], i == 0);
        if (handles[i] == INVALID_HANDLE_VALUE) {
            for (int j = 0; j < i; j++) {
                CloseHandle(handles[j]);
            }
            return shim_fail(LINUX_EBADF);
        }
    }
    PROCESS_INFORMATION info;
    DWORD error = shim_process_create(application, command_line, environment, handles, &info);
    for (int i = 0; i < 3; i++) {
        CloseHandle(handles[i]);
    }
    if (error != 0) {
        return shim_fail(shim_errno_from_win(error));
    }
    if (info.hThread != NULL) {
        CloseHandle(info.hThread);
    }
    if (!remember((int)info.dwProcessId, info.hProcess)) {
        CloseHandle(info.hProcess);
        return shim_fail(LINUX_EAGAIN);
    }
    return (int)info.dwProcessId;
}

/* The wait status of an exited child: exit code in the high byte, or the signal that ended it. */
/* A process that ended with 128 plus the number of a signal we sent it died of that signal (its default action). */
static int encode_status(DWORD exit_code, const Child *child)
{
    int killed_by = child->killed_by;
    if (killed_by == 0 && child->signaled != 0 && exit_code == (DWORD)(EXIT_KILLED_BASE + child->signaled)) {
        killed_by = child->signaled;
    }
    if (killed_by != 0) {
        return killed_by;
    }
    if (exit_code == STATUS_ACCESS_VIOLATION) {
        return SIGNAL_SEGV;
    }
    if (exit_code == (DWORD)STATUS_CONTROL_C_EXIT) {
        return SIGNAL_INT;
    }
    return (int)((exit_code & STATUS_CODE_MASK) << STATUS_EXIT_SHIFT);
}

static int finish(Child *child, int *status)
{
    DWORD code = 0;
    GetExitCodeProcess(child->process, &code);
    int pid = child->pid;
    if (status != NULL) {
        *status = encode_status(code, child);
    }
    CloseHandle(child->process);
    memset(child, 0, sizeof(*child));
    return pid;
}

int shim_process_wait(int pid, int *status, int no_wait)
{
    for (;;) {
        HANDLE handles[MAX_CHILDREN];
        size_t slots[MAX_CHILDREN];
        size_t count = 0;
        int result = -1;
        AcquireSRWLockExclusive(&g_lock);
        for (size_t i = 0; i < MAX_CHILDREN && count < MAXIMUM_WAIT_OBJECTS; i++) {
            if (g_children[i].pid != 0 && (pid == -1 || g_children[i].pid == pid)) {
                handles[count] = g_children[i].process;
                slots[count++] = i;
            }
        }
        for (size_t i = 0; i < count && result < 0; i++) {
            if (WaitForSingleObject(handles[i], 0) == WAIT_OBJECT_0) {
                result = finish(&g_children[slots[i]], status);
            }
        }
        ReleaseSRWLockExclusive(&g_lock);
        if (count == 0) {
            return shim_fail(LINUX_ECHILD);
        }
        if (result >= 0) {
            return result;
        }
        if (no_wait) {
            return 0;
        }
        shim_block_wait(handles, (DWORD)count, INFINITE, BLOCK_RESTARTABLE);
        if (shim_block_end()) {
            return shim_fail(LINUX_EINTR);
        }
    }
}

/* Ends a process the way a fatal signal would; a child of ours then reports that signal to waitpid. */
int shim_process_terminate(int pid, int signal_number)
{
    HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, (DWORD)pid);
    if (process == NULL) {
        return shim_fail(GetLastError() == ERROR_INVALID_PARAMETER ? LINUX_ESRCH : LINUX_EPERM);
    }
    shim_process_mark_killed(pid, signal_number);
    BOOL ok = TerminateProcess(process, (UINT)(EXIT_KILLED_BASE + signal_number));
    CloseHandle(process);
    return ok ? 0 : shim_fail_from_win();
}
