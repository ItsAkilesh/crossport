/*
 * File: shim/fork_proxy.c
 * Purpose: How a forked child starts programs: the child's requests and the parent's service thread that answers them
 * Author: Akilesh
 * Date: 2026-12-04
 *
 * A clone made by fork is not registered with the Win32 subsystem server, so CreateProcess crashes in it. The
 * parent keeps one service thread per child; the child sends it the command line, environment and its three
 * stream handles over a pipe pair, and the thread creates the process and duplicates the process handle back.
 */

#include <string.h>

#include "fork.h"

#define MAX_PAYLOAD_CHARS (4u * 1024u * 1024u)
#define THREAD_SKIP_ATTACH 0x2 /* THREAD_CREATE_FLAGS_SKIP_THREAD_ATTACH */

typedef LONG(NTAPI *NtCreateThreadExFunction)(HANDLE *thread, ACCESS_MASK access, void *attributes, HANDLE process,
                                              void *start, void *argument, ULONG flags, SIZE_T zero_bits,
                                              SIZE_T stack_commit, SIZE_T stack_reserve, void *attribute_list);

/* A spawn request from a clone. The three string blocks follow it: application, command line, environment. */
typedef struct {
    uint64_t handles[3];
    uint32_t application_chars;
    uint32_t command_chars;
    uint32_t environment_chars;
    uint32_t reserved;
} Request;

typedef struct {
    uint32_t error;
    uint32_t pid;
    uint64_t process;
} Reply;

typedef struct {
    HANDLE requests;
    HANDLE replies;
    HANDLE child;
} Service;

static SRWLOCK g_proxy_lock = SRWLOCK_INIT;
static int g_is_child;
static int g_parent_pid = 1;
static HANDLE g_request_out = INVALID_HANDLE_VALUE;
static HANDLE g_reply_in = INVALID_HANDLE_VALUE;

int shim_fork_is_child(void)
{
    return g_is_child;
}

int shim_fork_parent_pid(void)
{
    return g_parent_pid;
}

/* In the clone: from here on it starts programs through its parent. */
void shim_fork_enter_child(int parent_pid, HANDLE request_out, HANDLE reply_in)
{
    if (g_is_child) {
        CloseHandle(g_request_out);
        CloseHandle(g_reply_in);
    }
    g_is_child = 1;
    g_parent_pid = parent_pid;
    g_request_out = request_out;
    g_reply_in = reply_in;
    g_proxy_lock = (SRWLOCK)SRWLOCK_INIT;
}

static int pipe_write_all(HANDLE pipe, const void *data, size_t size)
{
    const uint8_t *bytes = (const uint8_t *)data;
    while (size > 0) {
        DWORD wrote = 0;
        if (!WriteFile(pipe, bytes, (DWORD)size, &wrote, NULL) || wrote == 0) {
            return 0;
        }
        bytes += wrote;
        size -= wrote;
    }
    return 1;
}

static int pipe_read_all(HANDLE pipe, void *data, size_t size)
{
    uint8_t *bytes = (uint8_t *)data;
    while (size > 0) {
        DWORD got = 0;
        if (!ReadFile(pipe, bytes, (DWORD)size, &got, NULL) || got == 0) {
            return 0;
        }
        bytes += got;
        size -= got;
    }
    return 1;
}

/* Characters in a double-NUL terminated environment block, terminators included. */
static size_t environment_chars(const wchar_t *block)
{
    const wchar_t *cursor = block;
    while (*cursor != 0) {
        cursor += wcslen(cursor) + 1;
    }
    return (size_t)(cursor - block) + 1;
}

/* The request as one block, or NULL: header, then application, command line and environment. */
static uint8_t *encode_request(const wchar_t *application, const wchar_t *command_line, const wchar_t *environment,
                               const HANDLE handles[3], size_t *size)
{
    Request header = {.application_chars = application != NULL ? (uint32_t)wcslen(application) + 1 : 0,
                      .command_chars = (uint32_t)wcslen(command_line) + 1,
                      .environment_chars = environment != NULL ? (uint32_t)environment_chars(environment) : 0};
    for (int i = 0; i < 3; i++) {
        header.handles[i] = (uint64_t)(uintptr_t)handles[i];
    }
    size_t chars = (size_t)header.application_chars + header.command_chars + header.environment_chars;
    *size = sizeof(header) + chars * sizeof(wchar_t);
    uint8_t *block = (uint8_t *)HeapAlloc(GetProcessHeap(), 0, *size);
    if (block == NULL || chars > MAX_PAYLOAD_CHARS) {
        HeapFree(GetProcessHeap(), 0, block);
        return NULL;
    }
    wchar_t *text = (wchar_t *)(block + sizeof(header));
    memcpy(block, &header, sizeof(header));
    memcpy(text, application, header.application_chars * sizeof(wchar_t));
    memcpy(text + header.application_chars, command_line, header.command_chars * sizeof(wchar_t));
    memcpy(text + header.application_chars + header.command_chars, environment, header.environment_chars * sizeof(wchar_t));
    return block;
}

DWORD shim_fork_proxy_start(const wchar_t *application, wchar_t *command_line, const wchar_t *environment,
                            HANDLE handles[3], PROCESS_INFORMATION *info)
{
    size_t size = 0;
    uint8_t *block = encode_request(application, command_line, environment, handles, &size);
    Reply reply = {.error = ERROR_NOT_SUPPORTED};
    if (block == NULL) {
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    AcquireSRWLockExclusive(&g_proxy_lock);
    int is_answered = pipe_write_all(g_request_out, block, size) && pipe_read_all(g_reply_in, &reply, sizeof(reply));
    ReleaseSRWLockExclusive(&g_proxy_lock);
    HeapFree(GetProcessHeap(), 0, block);
    if (!is_answered) {
        return ERROR_NOT_SUPPORTED;
    }
    if (reply.error == 0) {
        *info = (PROCESS_INFORMATION){.hProcess = (HANDLE)(uintptr_t)reply.process, .dwProcessId = reply.pid};
    }
    return reply.error;
}

/* Copies the clone's three stream handles into this process as inheritable handles. */
static DWORD import_handles(HANDLE child, const Request *request, HANDLE local[3])
{
    for (int i = 0; i < 3; i++) {
        if (!DuplicateHandle(child, (HANDLE)(uintptr_t)request->handles[i], GetCurrentProcess(), &local[i], 0, TRUE,
                             DUPLICATE_SAME_ACCESS)) {
            DWORD error = GetLastError();
            while (i-- > 0) {
                CloseHandle(local[i]);
            }
            return error;
        }
    }
    return 0;
}

/* Starts the requested program here and passes the process handle to the clone. */
static Reply serve_request(const Service *service, const Request *request, wchar_t *text)
{
    HANDLE local[3];
    PROCESS_INFORMATION info = {0};
    Reply reply = {0};
    reply.error = import_handles(service->child, request, local);
    if (reply.error != 0) {
        return reply;
    }
    const wchar_t *application = request->application_chars != 0 ? text : NULL;
    wchar_t *command_line = text + request->application_chars;
    const wchar_t *environment = request->environment_chars != 0 ? command_line + request->command_chars : NULL;
    reply.error = shim_process_create(application, command_line, environment, local, &info);
    for (int i = 0; i < 3; i++) {
        CloseHandle(local[i]);
    }
    if (reply.error != 0) {
        return reply;
    }
    HANDLE remote = NULL;
    if (DuplicateHandle(GetCurrentProcess(), info.hProcess, service->child, &remote, 0, FALSE, DUPLICATE_SAME_ACCESS)) {
        reply.process = (uint64_t)(uintptr_t)remote;
        reply.pid = info.dwProcessId;
    } else {
        reply.error = GetLastError();
        TerminateProcess(info.hProcess, 1);
    }
    CloseHandle(info.hProcess);
    if (info.hThread != NULL) {
        CloseHandle(info.hThread);
    }
    return reply;
}

/* Reads one request, answers it, and returns 0 when the clone has gone away. */
static int serve_one(const Service *service)
{
    Request request;
    if (!pipe_read_all(service->requests, &request, sizeof(request))) {
        return 0;
    }
    size_t chars = (size_t)request.application_chars + request.command_chars + request.environment_chars;
    wchar_t *text = chars <= MAX_PAYLOAD_CHARS && request.command_chars != 0
                        ? (wchar_t *)HeapAlloc(GetProcessHeap(), 0, chars * sizeof(wchar_t))
                        : NULL;
    if (text == NULL || !pipe_read_all(service->requests, text, chars * sizeof(wchar_t))) {
        HeapFree(GetProcessHeap(), 0, text);
        return 0;
    }
    Reply reply = serve_request(service, &request, text);
    HeapFree(GetProcessHeap(), 0, text);
    return pipe_write_all(service->replies, &reply, sizeof(reply));
}

static DWORD WINAPI serve(LPVOID argument)
{
    Service *service = (Service *)argument;
    while (serve_one(service)) {
    }
    CloseHandle(service->requests);
    CloseHandle(service->replies);
    CloseHandle(service->child);
    HeapFree(GetProcessHeap(), 0, service);
    return 0;
}


/*
 * A thread that the loader does not announce to the DLLs. In a clone, DLL_THREAD_ATTACH reaches user32 and imm32,
 * which depend on window-system state the clone does not have, and the process crashes. The service thread
 * needs nothing from any DLL's per-thread setup.
 */
HANDLE shim_create_quiet_thread(LPTHREAD_START_ROUTINE start, void *argument)
{
    NtCreateThreadExFunction create =
        (NtCreateThreadExFunction)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtCreateThreadEx");
    HANDLE thread = NULL;
    if (create != NULL &&
        create(&thread, THREAD_ALL_ACCESS, NULL, GetCurrentProcess(), (void *)start, argument, THREAD_SKIP_ATTACH, 0, 0, 0, NULL) == 0) {
        return thread;
    }
    return CreateThread(NULL, 0, start, argument, 0, NULL);
}

/* Starts the thread that serves a clone's spawn requests; it owns the handles from here on, even when it cannot start. */
int shim_fork_start_service(HANDLE requests, HANDLE replies, HANDLE child)
{
    Service *service = (Service *)HeapAlloc(GetProcessHeap(), 0, sizeof(*service));
    HANDLE thread = NULL;
    if (service != NULL) {
        *service = (Service){.requests = requests, .replies = replies, .child = child};
        thread = shim_create_quiet_thread(serve, service);
    }
    if (thread == NULL) {
        HeapFree(GetProcessHeap(), 0, service);
        CloseHandle(requests);
        CloseHandle(replies);
        CloseHandle(child);
        return 0;
    }
    CloseHandle(thread);
    return 1;
}

