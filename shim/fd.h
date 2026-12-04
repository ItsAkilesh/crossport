/*
 * File: shim/fd.h
 * Purpose: The file-descriptor table and path mapping that stdio and the POSIX file calls are built on
 * Author: Akilesh
 * Date: 2026-12-04
 */

#ifndef CROSSPORT_FD_H
#define CROSSPORT_FD_H

#include "libc_abi.h"

#define SHIM_PATH_MAX 4096
#define SHIM_MAX_FDS 1024

/* Linux x86-64 open(2) flags. */
enum {
    LINUX_O_ACCMODE = 3, LINUX_O_RDONLY = 0, LINUX_O_WRONLY = 1, LINUX_O_RDWR = 2, LINUX_O_CREAT = 0x40,
    LINUX_O_EXCL = 0x80, LINUX_O_TRUNC = 0x200, LINUX_O_APPEND = 0x400, LINUX_O_DIRECTORY = 0x10000
};

enum { LINUX_O_NONBLOCK = 0x800, LINUX_O_CLOEXEC = 0x80000 };

enum { LINUX_SEEK_SET = 0, LINUX_SEEK_CUR = 1, LINUX_SEEK_END = 2 };

/* What a descriptor is, which decides how it is read, written and waited on. */
typedef enum { FD_KIND_FILE = 0, FD_KIND_PIPE = 1, FD_KIND_EVENT = 2, FD_KIND_SOCKET = 3, FD_KIND_EPOLL = 4, FD_KIND_TIMER = 5,
               FD_KIND_RANDOM = 6, FD_KIND_COOKIE = 7 } FdKind; /* FD_KIND_RANDOM: /dev/urandom, backed by a NUL handle, read from the system generator;
                                          FD_KIND_COOKIE: a stream whose bytes come from functions the program supplied (fopencookie) */

/* An eventfd: a 64-bit counter and a Win32 event that is signalled while the counter is not zero. */
typedef struct {
    SRWLOCK lock;
    uint64_t counter;
    int is_semaphore;
    HANDLE event;
} EventState;

/* Linux paths to wide Windows paths (see path.c). Returns 0, or -1 with errno set. */
int shim_path_to_wide(const char *linux_path, wchar_t *out, size_t out_count);
/* The same, but a relative path stays relative in a forked child (program lookup searches PATH for a bare name). */
int shim_path_to_wide_as_given(const char *linux_path, wchar_t *out, size_t out_count);
int shim_wide_to_utf8(const wchar_t *wide, char *out, size_t out_size);
/* Absolute Windows path in the form Linux programs expect: slashes, and the drive as the first component (/C:/dir). */
int shim_wide_to_linux_path(const wchar_t *wide, char *out, size_t out_size);

/* Makes the three standard descriptors; called once at startup. */
void fd_init(void);

/* Descriptor operations. All return -1 with errno set on failure, like their POSIX counterparts. */
/* Fills `buffer` with cryptographically random bytes; also works in a forked child (see random.c). Returns 0, or -1 with errno set. */
int shim_random_fill(void *buffer, size_t count);

int shim_fd_open(const char *path, int flags, int mode);
int shim_fd_adopt(HANDLE handle, int flags);
/* Like shim_fd_adopt for descriptors that are not plain files; `state` is owned by the descriptor. */
int shim_fd_adopt_kind(FdKind kind, HANDLE handle, void *state, int flags);
int shim_fd_adopt_at(int target, FdKind kind, HANDLE handle, void *state, int flags);
FdKind shim_fd_kind(int fd);
void *shim_fd_state(int fd);
/* The status flags (access mode, O_NONBLOCK, O_APPEND) of a descriptor, or -1 for a bad one. */
int shim_fd_flags(int fd);
int shim_fd_set_nonblocking(int fd, int is_nonblocking);

/* One descriptor handed to poll (struct pollfd). */
typedef struct {
    int fd;
    int16_t events;
    int16_t revents;
} ShimPollFd;

/* The poll engine behind poll, select and epoll: fills revents and returns how many are ready (or -1). */
int64_t shim_poll(ShimPollFd *fds, uint64_t count, int64_t timeout_ms);
/* Marks a descriptor as fed by Win32 window messages (an X connection): while it is polled, the engine calls
 * `pump` to dispatch pending messages and also wakes when one arrives. `pump` makes the descriptor readable. */
void shim_poll_set_message_source(int fd, void (SYSV *pump)(void));

/* A timerfd: a waitable timer that counts expirations. */
typedef struct {
    HANDLE timer;
    int clock;
    int64_t interval_100ns;
    int64_t next_expiry_100ns; /* on the timer's own clock, 0 when disarmed */
} TimerState;

int64_t shim_timer_read(int fd, void *buffer, size_t count);
int shim_timer_close(TimerState *state);
int shim_epoll_close(void *state);

/* A Winsock socket. The Win32 socket is always non-blocking; blocking is emulated by waiting for `event`. */
typedef struct {
    UINT_PTR socket;
    HANDLE event;
    int family; /* the Linux address family the program asked for */
    int type;
    char *abstract_path; /* the file standing in for a bound abstract Unix-domain name, or NULL */
    int is_raw; /* a handle Winsock does not know (copied in a forked child): read, write and close go through the file API */
    int has_stash; /* a byte a readiness probe read ahead (see shim_socket_probe_readable), returned by the next read */
    unsigned char stash;
} SocketState;

/* Whether a read on a socket would return at once, when Winsock cannot be asked (a forked child); see sock_io.c. */
int shim_socket_probe_readable(SocketState *state);

/* Socket reads and writes behind read(2) and write(2); see sock.c. */
int64_t shim_socket_read(int fd, void *buffer, size_t count);
int64_t shim_socket_write(int fd, const void *buffer, size_t count);
int shim_socket_close(SocketState *state);
/* A new socket for the same endpoint as socket descriptor `from`, with its state; NULL on failure (errno set). */
SocketState *shim_socket_duplicate_state(int from);

/* eventfd counter operations (fd_event.c). Both block unless the descriptor is non-blocking. */
int64_t shim_event_read(int fd, void *buffer, size_t count);
int64_t shim_event_write(int fd, const void *buffer, size_t count);
/* Poll readiness bits (POLLIN, POLLOUT, POLLHUP) of one descriptor; see poll.c. */
short shim_fd_ready(int fd, short wanted);
/* A Win32 handle that becomes signalled when the descriptor may be ready, or NULL when it must be polled. */
HANDLE shim_fd_wait_handle(int fd);
int shim_fd_close(int fd);
int64_t shim_fd_read(int fd, void *buffer, size_t count);
int64_t shim_fd_write(int fd, const void *buffer, size_t count);
int64_t shim_fd_seek(int fd, int64_t offset, int whence);
HANDLE shim_fd_handle(int fd);

/* Fills a Linux struct stat (144 bytes) for an open handle or a path. */
int shim_stat_handle(HANDLE handle, void *stat_buffer);
int shim_stat_path(const char *path, void *stat_buffer);

/* POSIX calls other units of the shim use; defined in posix_fd.c and posix_fs.c. */
LIBC_FN int sysv_isatty(int fd);
LIBC_FN int sysv_mkstemp64(char *pattern);
LIBC_FN int sysv_unlink(const char *path);
LIBC_FN int sysv_rmdir(const char *path);

/* fopencookie support (fd_cookie.c): a descriptor whose reads, writes, seeks and close call the program's own functions. */
int shim_cookie_open(void *cookie, const void *functions, int flags);
int64_t shim_cookie_read(void *state, void *buffer, size_t count);
int64_t shim_cookie_write(void *state, const void *buffer, size_t count);
int64_t shim_cookie_seek(void *state, int64_t offset, int whence);
int shim_cookie_close(void *state);

#endif
