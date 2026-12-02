/*
 * File: shim/sock_pair.c
 * Purpose: socketpair on Winsock AF_UNIX (a listener on a private path, one connect and one accept), or a duplex pipe in a forked child
 * Author: Akilesh
 * Date: 2026-12-01
 */

#include <stddef.h>
#include <string.h>

#include "sock.h"

#include <afunix.h>

#include "fork.h"

#define PIPE_NAME_CHARS 96
#define PIPE_NAME_FORMAT L"\\\\.\\pipe\\crossport-pair-%lu-%ld-%lu"
#define PAIR_PIPE_BYTES 65536

#define UNIX_PATH_MAX 108
#define PAIR_PATH_FORMAT "/tmp/crossport-pair-%lu-%ld"
#define PAIR_BACKLOG 1

LIBC_FN int sysv_snprintf(char *buffer, size_t size, const char *format, ...);

static volatile LONG g_pair_counter;

/* Listens on a fresh private path, connects to it and accepts: the two ends are the pair. */
static int connect_through(SOCKET listener, SOCKET client, const char *windows_path, SOCKET *server)
{
    SOCKADDR_UN address = {.sun_family = AF_UNIX};
    strncpy(address.sun_path, windows_path, sizeof(address.sun_path) - 1);
    if (bind(listener, (SOCKADDR *)&address, sizeof(address)) != 0 || listen(listener, PAIR_BACKLOG) != 0 ||
        connect(client, (SOCKADDR *)&address, sizeof(address)) != 0) {
        return -1;
    }
    *server = accept(listener, NULL, NULL);
    return *server == INVALID_SOCKET ? -1 : 0;
}

static int make_pair(SOCKET *server, SOCKET *client)
{
    char linux_path[SHIM_PATH_MAX];
    char windows_path[UNIX_PATH_MAX] = {0};
    sysv_snprintf(linux_path, sizeof(linux_path), PAIR_PATH_FORMAT, (unsigned long)GetCurrentProcessId(), (long)InterlockedIncrement(&g_pair_counter));
    SOCKET listener = socket(AF_UNIX, SOCK_STREAM, 0);
    *client = socket(AF_UNIX, SOCK_STREAM, 0);
    *server = INVALID_SOCKET;
    int is_ready = listener != INVALID_SOCKET && *client != INVALID_SOCKET &&
                   shim_path_to_windows(linux_path, windows_path, sizeof(windows_path)) == 0 &&
                   connect_through(listener, *client, windows_path, server) == 0;
    int error = is_ready ? 0 : shim_fail_from_win();
    if (listener != INVALID_SOCKET) {
        closesocket(listener);
    }
    DeleteFileA(windows_path);
    if (!is_ready && *client != INVALID_SOCKET) {
        closesocket(*client);
    }
    return is_ready ? 0 : error;
}

/* A forked child cannot create Winsock sockets, so its pair is a duplex named pipe: both ends are descriptors that use the file API. */
static int make_pipe_pair(int domain, int type, int fds[2])
{
    static volatile LONG counter;
    wchar_t name[PIPE_NAME_CHARS];
    wsprintfW(name, PIPE_NAME_FORMAT, GetCurrentProcessId(), InterlockedIncrement(&counter), GetTickCount());
    HANDLE first = CreateNamedPipeW(name, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                    PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, PAIR_PIPE_BYTES,
                                    PAIR_PIPE_BYTES, 0, NULL);
    if (first == INVALID_HANDLE_VALUE) {
        return shim_fail_from_win();
    }
    HANDLE second = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    if (second == INVALID_HANDLE_VALUE) {
        int error = shim_fail_from_win();
        CloseHandle(first);
        return error;
    }
    fds[0] = shim_socket_adopt_raw(first, domain, LINUX_SOCK_STREAM, type);
    fds[1] = fds[0] < 0 ? -1 : shim_socket_adopt_raw(second, domain, LINUX_SOCK_STREAM, type);
    if (fds[1] < 0) {
        if (fds[0] >= 0) {
            shim_fd_close(fds[0]);
        } else {
            CloseHandle(second);
        }
        return -1;
    }
    return 0;
}

/* A connected pair of Unix-domain stream sockets. */
LIBC_FN int sysv_socketpair(int domain, int type, int protocol, int fds[2])
{
    SOCKET server;
    SOCKET client;
    (void)protocol;
    if (domain != LINUX_AF_UNIX) {
        return shim_fail(LINUX_EOPNOTSUPP);
    }
    if ((type & LINUX_SOCK_TYPE_MASK) != LINUX_SOCK_STREAM) {
        return shim_fail(LINUX_EOPNOTSUPP);
    }
    if (shim_fork_is_child()) {
        return make_pipe_pair(domain, type, fds);
    }
    shim_winsock_init();
    if (make_pair(&server, &client) != 0) {
        return -1;
    }
    fds[0] = shim_socket_adopt(server, domain, LINUX_SOCK_STREAM, type);
    fds[1] = shim_socket_adopt(client, domain, LINUX_SOCK_STREAM, type);
    return (fds[0] < 0 || fds[1] < 0) ? -1 : 0;
}
