/*
 * File: shim/sock_io.c
 * Purpose: Stream and datagram I/O on sockets: recv, recvfrom, send and sendto
 * Author: Akilesh
 * Date: 2026-12-01
 */

#include <string.h>

#include "sock.h"

#define MAX_IO_CHUNK 0x40000000
#define DEVICE_NOT_READY_ERROR 21 /* ERROR_NOT_READY: the file API's report that a non-blocking endpoint cannot move bytes yet */
#define WAIT_SLICE_MS 50 /* how long a file-API request waits before it is cancelled and tried again */

/* True when a Winsock call must be redone through the file API: the descriptor is a raw handle, or Winsock does not know the
 * handle. In a process made by fork (RtlCloneUserProcess) Winsock's tables are stale, so its calls on an inherited socket fail
 * with WSAENOTSOCK and a handle copied there is unknown to it, while ReadFile and WriteFile work on the same handle. */
static int needs_file_io(const SocketState *state, int result)
{
    return state->is_raw || (result < 0 && WSAGetLastError() == WSAENOTSOCK);
}

/* send or recv through WriteFile or ReadFile with an OVERLAPPED of its own (the endpoint is opened for overlapped I/O, so a request
 * with none could be left pending and finish into the buffer later). Waits up to `wait_ms` for the request, then cancels it and
 * keeps whatever it moved in the meantime. Returns the byte count (0 for end of stream on a read), or -1 with the error in
 * GetLastError (WSAEWOULDBLOCK when nothing moved within the wait). */
static int file_transfer(SocketState *state, void *buffer, int chunk, int is_send, DWORD wait_ms)
{
    if (!is_send && state->has_stash && chunk > 0) {
        *(char *)buffer = (char)state->stash; /* the byte a readiness probe already read: a stream may return fewer bytes than asked */
        state->has_stash = 0;
        return 1;
    }
    HANDLE endpoint = (HANDLE)state->socket;
    OVERLAPPED request = {0};
    request.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (request.hEvent == NULL) {
        return -1;
    }
    BOOL is_started = is_send ? WriteFile(endpoint, buffer, (DWORD)chunk, NULL, &request) : ReadFile(endpoint, buffer, (DWORD)chunk, NULL, &request);
    DWORD moved = 0;
    BOOL is_done = is_started;
    DWORD error = is_started ? ERROR_SUCCESS : GetLastError();
    if (is_started || error == ERROR_IO_PENDING) {
        if (!is_started && WaitForSingleObject(request.hEvent, wait_ms) != WAIT_OBJECT_0) {
            CancelIoEx(endpoint, &request);
        }
        is_done = GetOverlappedResult(endpoint, &request, &moved, TRUE);
        error = is_done ? ERROR_SUCCESS : GetLastError();
    }
    CloseHandle(request.hEvent);
    if (is_done) {
        return (int)moved;
    }
    if (!is_send && (error == ERROR_BROKEN_PIPE || error == ERROR_HANDLE_EOF)) {
        return 0;
    }
    SetLastError(error == ERROR_OPERATION_ABORTED || error == DEVICE_NOT_READY_ERROR ? WSAEWOULDBLOCK : error);
    return -1;
}

/* Whether a read would return at once, for a socket Winsock cannot be asked about (see needs_file_io): reads one byte without
 * waiting and keeps it for the next read. End of stream counts as readable. */
int shim_socket_probe_readable(SocketState *state)
{
    if (state->has_stash) {
        return 1;
    }
    int got = file_transfer(state, &state->stash, 1, 0, 0);
    state->has_stash = got == 1;
    return got >= 0;
}

static int64_t receive(int fd, void *buffer, size_t count, int flags, SOCKADDR *from, int *from_length)
{
    SocketState *state = shim_socket_state(fd);
    if (state == NULL) {
        return -1;
    }
    int chunk = count > MAX_IO_CHUNK ? MAX_IO_CHUNK : (int)count;
    for (;;) {
        int got = recvfrom(state->socket, (char *)buffer, chunk, (flags & LINUX_MSG_PEEK) ? MSG_PEEK : 0, from, from_length);
        int is_blocking = (flags & LINUX_MSG_DONTWAIT) == 0 && (shim_fd_flags(fd) & LINUX_O_NONBLOCK) == 0;
        if (from == NULL && (flags & LINUX_MSG_PEEK) == 0 && needs_file_io(state, got)) {
            got = file_transfer(state, buffer, chunk, 0, is_blocking ? WAIT_SLICE_MS : 0);
            if (got < 0 && is_blocking && GetLastError() == WSAEWOULDBLOCK) {
                continue; /* the request already waited */
            }
        }
        if (got >= 0) {
            return got;
        }
        if (WSAGetLastError() == WSAECONNRESET && state->type == LINUX_SOCK_STREAM) {
            return shim_fail(LINUX_ECONNRESET);
        }
        if (!shim_socket_should_retry(fd, state, (flags & LINUX_MSG_DONTWAIT) != 0)) {
            return shim_fail_from_win();
        }
    }
}

LIBC_FN int64_t sysv_recv(int fd, void *buffer, size_t count, int flags)
{
    return receive(fd, buffer, count, flags, NULL, NULL);
}

LIBC_FN int64_t sysv_recvfrom(int fd, void *buffer, size_t count, int flags, void *address, uint32_t *length)
{
    SOCKADDR_STORAGE from;
    int from_length = sizeof(from);
    int64_t got = receive(fd, buffer, count, flags, (SOCKADDR *)&from, &from_length);
    if (got >= 0 && address != NULL && length != NULL) {
        int written = shim_sockaddr_to_linux((SOCKADDR *)&from, from_length, address, *length);
        *length = written >= 0 ? (uint32_t)written : *length;
    }
    return got;
}

static int64_t transmit(int fd, const void *buffer, size_t count, int flags, const SOCKADDR *to, int to_length)
{
    SocketState *state = shim_socket_state(fd);
    size_t done = 0;
    if (state == NULL) {
        return -1;
    }
    while (done < count || count == 0) {
        int chunk = (count - done) > MAX_IO_CHUNK ? MAX_IO_CHUNK : (int)(count - done);
        int sent = to != NULL ? sendto(state->socket, (const char *)buffer + done, chunk, 0, to, to_length)
                              : send(state->socket, (const char *)buffer + done, chunk, 0);
        int is_blocking = (flags & LINUX_MSG_DONTWAIT) == 0 && (shim_fd_flags(fd) & LINUX_O_NONBLOCK) == 0;
        if (to == NULL && needs_file_io(state, sent)) {
            sent = file_transfer(state, (char *)buffer + done, chunk, 1, is_blocking ? WAIT_SLICE_MS : 0);
            if (sent < 0 && is_blocking && GetLastError() == WSAEWOULDBLOCK) {
                continue; /* the request already waited */
            }
        }
        if (sent >= 0) {
            done += (size_t)sent;
            if (count == 0 || state->type != LINUX_SOCK_STREAM) {
                break;
            }
        } else if (!shim_socket_should_retry(fd, state, (flags & LINUX_MSG_DONTWAIT) != 0)) {
            return done > 0 ? (int64_t)done : shim_fail_from_win();
        }
    }
    return (int64_t)done;
}

LIBC_FN int64_t sysv_send(int fd, const void *buffer, size_t count, int flags)
{
    return transmit(fd, buffer, count, flags, NULL, 0);
}

LIBC_FN int64_t sysv_sendto(int fd, const void *buffer, size_t count, int flags, const void *address, uint32_t length)
{
    SOCKADDR_STORAGE converted;
    if (address == NULL) {
        return transmit(fd, buffer, count, flags, NULL, 0);
    }
    int size = shim_sockaddr_to_windows(address, (int)length, &converted);
    return size < 0 ? -1 : transmit(fd, buffer, count, flags, (const SOCKADDR *)&converted, size);
}

int64_t shim_socket_read(int fd, void *buffer, size_t count)
{
    return receive(fd, buffer, count, 0, NULL, NULL);
}

int64_t shim_socket_write(int fd, const void *buffer, size_t count)
{
    return transmit(fd, buffer, count, 0, NULL, 0);
}
