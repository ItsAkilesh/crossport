/*
 * File: shim/fork_pipe.c
 * Purpose: Anonymous pipes that also work in a forked child, where CreatePipe fails
 * Author: Akilesh
 * Date: 2026-12-01
 */

#include "fork.h"

#define PIPE_NAME_CHARS 96
#define DEFAULT_PIPE_BYTES 4096

/*
 * An anonymous pipe. CreatePipe keeps a handle to the pipe device from its first call, and that handle is not
 * inherited by a clone, so there it fails with ERROR_INVALID_HANDLE. A clone builds the pair from a uniquely
 * named pipe instead, which opens the device afresh.
 */
BOOL shim_create_pipe(HANDLE *read_end, HANDLE *write_end, SECURITY_ATTRIBUTES *attributes, DWORD size)
{
    static volatile LONG counter;
    wchar_t name[PIPE_NAME_CHARS];
    if (!shim_fork_is_child()) {
        return CreatePipe(read_end, write_end, attributes, size);
    }
    wsprintfW(name, L"\\\\.\\pipe\\crossport-pipe-%lu-%ld-%lu", GetCurrentProcessId(), InterlockedIncrement(&counter),
              GetTickCount());
    DWORD buffer = size != 0 ? size : DEFAULT_PIPE_BYTES;
    *read_end = CreateNamedPipeW(name, PIPE_ACCESS_INBOUND | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                 PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, buffer,
                                 buffer, 0, attributes);
    if (*read_end == INVALID_HANDLE_VALUE) {
        return FALSE;
    }
    *write_end = CreateFileW(name, GENERIC_WRITE, 0, attributes, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (*write_end == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        CloseHandle(*read_end);
        SetLastError(error);
        return FALSE;
    }
    return TRUE;
}
