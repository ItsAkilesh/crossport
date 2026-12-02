/*
 * File: tests/corpus/fork/fork.c
 * Purpose: Exercise fork: wait status, copied memory, pipes and socket pairs between parent and child, fork then exec, nested forks
 * Author: Akilesh
 * Date: 2026-12-01
 *
 * The program runs itself again (through /proc/self/exe) as the exec target. Every fork is preceded by fflush, so
 * buffered output is not duplicated into the child on either system.
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define EXEC_FLAG "--exec-child"
#define CHILD_EXIT_CODE 3
#define EXEC_EXIT_CODE 5
#define GRANDCHILD_EXIT_CODE 9
#define CHILD_COUNT 3
#define BUFFER_BYTES 256
#define PATH_BYTES 1024
#define INITIAL_VALUE 11
#define CHANGED_VALUE 99
#define DUP_TARGET_FD 20
#define LOCAL_TIME_PROBE 1700000000 /* 2023-11-14 22:13:20 UTC: the year is 2023 in every zone */
#define LOCAL_TIME_PROBE_YEAR 123

static int g_value = INITIAL_VALUE;
static int g_failures;

static void expect(int condition, const char *what)
{
    printf("%s: %s\n", what, condition ? "ok" : "FAILED");
    g_failures += !condition;
}

static int exit_code_of(int status)
{
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static void test_wait_and_memory(void)
{
    char *heap = strdup("parent heap");
    int parent_pid = (int)getpid();
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        g_value = CHANGED_VALUE;
        heap[0] = 'C';
        _exit(getppid() == parent_pid && getpid() != parent_pid && g_value == CHANGED_VALUE ? CHILD_EXIT_CODE : 1);
    }
    int status = 0;
    expect(pid > 0, "fork returns a child id");
    expect(waitpid(pid, &status, 0) == pid, "waitpid returns the forked child");
    expect(exit_code_of(status) == CHILD_EXIT_CODE, "child exit code and ids");
    expect(g_value == INITIAL_VALUE && strcmp(heap, "parent heap") == 0, "child writes do not reach the parent");
    free(heap);
}

static void test_pipe(void)
{
    int ends[2];
    char text[BUFFER_BYTES] = {0};
    expect(pipe(ends) == 0, "pipe");
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        close(ends[0]);
        const char message[] = "hello from the child";
        _exit(write(ends[1], message, sizeof(message) - 1) == (ssize_t)sizeof(message) - 1 ? 0 : 1);
    }
    close(ends[1]);
    size_t total = 0;
    ssize_t count;
    while ((count = read(ends[0], text + total, sizeof(text) - 1 - total)) > 0) {
        total += (size_t)count;
    }
    close(ends[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    printf("parent read <%s>\n", text);
    expect(exit_code_of(status) == 0 && strcmp(text, "hello from the child") == 0, "pipe carries the child's bytes to EOF");
}

static void test_socketpair(void)
{
    int ends[2];
    expect(socketpair(AF_UNIX, SOCK_STREAM, 0, ends) == 0, "socketpair");
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        close(ends[0]);
        char question[BUFFER_BYTES] = {0};
        const char ask[] = "ping";
        int is_ok = write(ends[1], ask, sizeof(ask) - 1) == (ssize_t)sizeof(ask) - 1 && read(ends[1], question, sizeof(question) - 1) == 4;
        _exit(is_ok && strcmp(question, "pong") == 0 ? 0 : 1);
    }
    close(ends[1]);
    char heard[BUFFER_BYTES] = {0};
    expect(read(ends[0], heard, sizeof(heard) - 1) == 4 && strcmp(heard, "ping") == 0, "socketpair carries the child's bytes to the parent");
    expect(write(ends[0], "pong", 4) == 4, "socketpair carries the parent's bytes to the child");
    close(ends[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    printf("socketpair child exit %d\n", exit_code_of(status));
    expect(exit_code_of(status) == 0, "socketpair child saw the reply");
}

/* A duplicated socket descriptor must still be a socket: rsync's child moves its socket pair onto stdin and stdout this way. */
static int duplicated_socket_carries_bytes(int source, int target_fd, int peer)
{
    char heard[BUFFER_BYTES] = {0};
    int is_ok = dup2(source, target_fd) == target_fd && write(target_fd, "dup!", 4) == 4 && read(peer, heard, sizeof(heard) - 1) == 4;
    close(target_fd);
    return is_ok && strcmp(heard, "dup!") == 0;
}

static void test_socket_dup(void)
{
    int ends[2];
    expect(socketpair(AF_UNIX, SOCK_STREAM, 0, ends) == 0, "socketpair for dup");
    expect(duplicated_socket_carries_bytes(ends[1], DUP_TARGET_FD, ends[0]), "a dup2 of a socket carries bytes");
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        _exit(duplicated_socket_carries_bytes(ends[1], DUP_TARGET_FD, ends[0]) ? 0 : 1);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    expect(exit_code_of(status) == 0, "a dup2 of a socket carries bytes in a forked child");
    close(ends[0]);
    close(ends[1]);
}

/* A child that ends through exit(): atexit handlers run and buffered output is flushed (rsync's receiver ends this way). */
static void child_atexit(void)
{
    printf("child atexit handler ran\n");
}

static void test_child_exit_runs_handlers(void)
{
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        atexit(child_atexit);
        printf("child output flushed at exit\n");
        exit(CHILD_EXIT_CODE);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    printf("exit() child status code %d\n", exit_code_of(status));
    expect(exit_code_of(status) == CHILD_EXIT_CODE, "a child that calls exit() reports its status");
}

/* localtime_r with no TZ set asks the system for its zone; that must work in a forked child (the time is fixed, the result is not printed). */
static void test_child_local_time(void)
{
    const time_t moment = LOCAL_TIME_PROBE;
    unsetenv("TZ");
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        struct tm broken;
        _exit(localtime_r(&moment, &broken) != NULL && broken.tm_year == LOCAL_TIME_PROBE_YEAR ? 0 : 1);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    expect(exit_code_of(status) == 0, "localtime_r works in a forked child without TZ");
}

/* A socket pair made inside a forked child (rsync's receiver makes one for its error channel), used by the child and a grandchild. */
static int child_socketpair_failures(void)
{
    int ends[2];
    char heard[BUFFER_BYTES] = {0};
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, ends) != 0) {
        return 1;
    }
    int failures = write(ends[1], "self", 4) == 4 && read(ends[0], heard, sizeof(heard) - 1) == 4 && strcmp(heard, "self") == 0 ? 0 : 2;
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        close(ends[0]);
        _exit(write(ends[1], "deep", 4) == 4 ? 0 : 1);
    }
    close(ends[1]);
    memset(heard, 0, sizeof(heard));
    failures |= read(ends[0], heard, sizeof(heard) - 1) == 4 && strcmp(heard, "deep") == 0 ? 0 : 4;
    int status = 0;
    waitpid(pid, &status, 0);
    failures |= exit_code_of(status) == 0 ? 0 : 8;
    failures |= read(ends[0], heard, sizeof(heard) - 1) == 0 ? 0 : 16; /* the grandchild is gone, so end of stream */
    close(ends[0]);
    return failures;
}

static void test_socketpair_in_child(void)
{
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        _exit(child_socketpair_failures());
    }
    int status = 0;
    waitpid(pid, &status, 0);
    printf("socketpair in child failure bits: %d\n", exit_code_of(status));
    expect(exit_code_of(status) == 0, "a forked child can make and use a socket pair, and fork again");
}

/* Bit for each file-system call that failed in the child; zero means all worked. */
static int child_file_system_failures(const char *directory)
{
    char path[PATH_BYTES];
    char text[PATH_BYTES] = {0};
    struct stat details;
    int failures = 0;
    snprintf(path, sizeof(path), "%s/child.txt", directory);
    failures |= stat(directory, &details) == 0 && S_ISDIR(details.st_mode) ? 0 : 1 << 0;
    int handle = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    failures |= handle >= 0 && write(handle, "from child", 10) == 10 ? 0 : 1 << 1;
    if (handle >= 0) {
        close(handle);
    }
    failures |= stat(path, &details) == 0 && details.st_size == 10 ? 0 : 1 << 2;
    handle = open(path, O_RDONLY);
    failures |= handle >= 0 && read(handle, text, sizeof(text) - 1) == 10 && strcmp(text, "from child") == 0 ? 0 : 1 << 3;
    if (handle >= 0) {
        close(handle);
    }
    snprintf(text, sizeof(text), "%s/made", directory);
    failures |= mkdir(text, 0755) == 0 && stat(text, &details) == 0 ? 0 : 1 << 4;
    failures |= access(path, R_OK) == 0 ? 0 : 1 << 5;
    failures |= unlink(path) == 0 && stat(path, &details) != 0 ? 0 : 1 << 6;
    rmdir(text);
    snprintf(text, sizeof(text), "%s/not-there/", directory);
    failures |= stat(text, &details) != 0 && errno == ENOENT ? 0 : 1 << 7;
    failures |= stat("child-relative-missing/", &details) != 0 && errno == ENOENT ? 0 : 1 << 8; /* a relative path before any chdir */
    failures |= stat(".", &details) == 0 ? 0 : 1 << 9;
    failures |= chdir(directory) == 0 && stat(".", &details) == 0 ? 0 : 1 << 10;
    return failures;
}

static void test_child_file_system(void)
{
    char directory[PATH_BYTES / 2];
    expect(getcwd(directory, sizeof(directory)) != NULL, "getcwd");
    char moved_to[PATH_BYTES];
    snprintf(moved_to, sizeof(moved_to), "%s/cwd-sub", directory);
    /* Windows gives the process a new, non-inheritable directory handle when it changes directory. */
    expect(mkdir(moved_to, 0755) == 0 && chdir(moved_to) == 0, "chdir to another directory before fork");
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        _exit(child_file_system_failures(directory));
    }
    int status = 0;
    waitpid(pid, &status, 0);
    printf("child file-system failure bits: %d\n", exit_code_of(status));
    expect(exit_code_of(status) == 0, "a forked child can stat, open, write, read, mkdir and unlink");
    expect(chdir(directory) == 0 && rmdir(moved_to) == 0, "the parent returns to its directory");
}

static void test_exec_with_redirect(void)
{
    int ends[2];
    char text[BUFFER_BYTES] = {0};
    expect(pipe(ends) == 0, "pipe for exec");
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        close(ends[0]);
        dup2(ends[1], STDOUT_FILENO);
        close(ends[1]);
        execl("/proc/self/exe", "fork", EXEC_FLAG, "alpha", "beta gamma", (char *)NULL);
        _exit(127);
    }
    close(ends[1]);
    size_t total = 0;
    ssize_t count;
    while ((count = read(ends[0], text + total, sizeof(text) - 1 - total)) > 0) {
        total += (size_t)count;
    }
    close(ends[0]);
    int status = 0;
    expect(waitpid(pid, &status, 0) == pid, "waitpid after exec");
    printf("exec output <%s>\n", text);
    expect(exit_code_of(status) == EXEC_EXIT_CODE, "exec status reaches the parent");
    expect(strcmp(text, "exec child: alpha|beta gamma\n") == 0, "exec output is redirected through the pipe");
}

static void test_several_children(void)
{
    pid_t pids[CHILD_COUNT];
    for (int i = 0; i < CHILD_COUNT; i++) {
        fflush(stdout);
        pids[i] = fork();
        if (pids[i] == 0) {
            _exit(10 + i);
        }
    }
    int sum = 0;
    int reaped = 0;
    for (int i = 0; i < CHILD_COUNT; i++) {
        int status = 0;
        pid_t done = wait(&status);
        for (int j = 0; j < CHILD_COUNT; j++) {
            reaped += done == pids[j];
        }
        sum += exit_code_of(status);
    }
    int status = 0;
    expect(reaped == CHILD_COUNT && sum == 10 + 11 + 12, "wait reaps every child once");
    expect(waitpid(-1, &status, WNOHANG) == -1, "no children are left");
}

static void test_nested_fork(void)
{
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        fflush(stdout);
        pid_t inner = fork();
        if (inner == 0) {
            execl("/proc/self/exe", "fork", EXEC_FLAG, "nested", (char *)NULL);
            _exit(127);
        }
        int status = 0;
        waitpid(inner, &status, 0);
        _exit(exit_code_of(status) == EXEC_EXIT_CODE ? GRANDCHILD_EXIT_CODE : 1);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    expect(exit_code_of(status) == GRANDCHILD_EXIT_CODE, "a child can fork and exec its own child");
}

static int run_exec_child(int argc, char **argv)
{
    printf("exec child:");
    for (int i = 2; i < argc; i++) {
        printf("%s%s", i == 2 ? " " : "|", argv[i]);
    }
    printf("\n");
    fflush(stdout);
    return EXEC_EXIT_CODE;
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], EXEC_FLAG) == 0) {
        return run_exec_child(argc, argv);
    }
    test_wait_and_memory();
    test_pipe();
    test_socketpair();
    test_socket_dup();
    test_child_file_system();
    test_socketpair_in_child();
    test_child_local_time();
    test_child_exit_runs_handlers();
    test_exec_with_redirect();
    test_several_children();
    test_nested_fork();
    printf("failures: %d\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
