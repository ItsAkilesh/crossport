/*
 * File: tests/corpus/path_walk/path_walk.c
 * Purpose: Walk the working directory from the root one component at a time with openat, as rsync's symlink-safe chdir does
 * Author: Akilesh
 * Date: 2026-12-04
 *
 * Prints no path, so the output is the same wherever the program runs. A name opened with O_DIRECTORY that is not a
 * directory must fail with ENOTDIR, which rsync relies on.
 */

#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define PATH_BYTES 4096
#define WALK_FLAGS (O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_PATH | O_DIRECTORY)

static int g_failures;

static void expect(int condition, const char *what)
{
    printf("%s: %s\n", what, condition ? "ok" : "FAILED");
    g_failures += !condition;
}

/* Opens `path` from the root, one component at a time. Returns the descriptor of the last directory, or -1. */
static int walk_from_root(const char *path)
{
    char copy[PATH_BYTES];
    char *save = NULL;
    int fd = open("/", O_RDONLY | O_CLOEXEC | O_PATH | O_DIRECTORY);
    strncpy(copy, path, sizeof(copy) - 1);
    copy[sizeof(copy) - 1] = '\0';
    for (char *part = strtok_r(copy, "/", &save); part != NULL && fd >= 0; part = strtok_r(NULL, "/", &save)) {
        struct stat info;
        int next = fstatat(fd, part, &info, AT_SYMLINK_NOFOLLOW) == 0 ? openat(fd, part, WALK_FLAGS) : -1;
        close(fd);
        fd = next;
    }
    return fd;
}

static void test_walk(void)
{
    char here[PATH_BYTES];
    char after[PATH_BYTES];
    expect(getcwd(here, sizeof(here)) != NULL, "getcwd");
    int fd = walk_from_root(here);
    expect(fd >= 0, "every component of the working directory opens from the root");
    expect(fd >= 0 && fchdir(fd) == 0, "fchdir to the walked directory works");
    expect(getcwd(after, sizeof(after)) != NULL && strcmp(here, after) == 0, "it is the same directory");
    if (fd >= 0) {
        close(fd);
    }
}

static void test_directory_flag_on_a_file(void)
{
    int file = open("plain.txt", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    expect(file >= 0 && write(file, "x", 1) == 1, "a file is created");
    if (file >= 0) {
        close(file);
    }
    errno = 0;
    int as_directory = open("plain.txt", O_RDONLY | O_DIRECTORY);
    expect(as_directory < 0 && errno == ENOTDIR, "opening a file with O_DIRECTORY fails with ENOTDIR");
    if (as_directory >= 0) {
        close(as_directory);
    }
    int plain = open("plain.txt", O_RDONLY);
    expect(plain >= 0, "the same file opens without O_DIRECTORY");
    if (plain >= 0) {
        close(plain);
    }
    unlink("plain.txt");
}

int main(void)
{
    test_walk();
    test_directory_flag_on_a_file();
    printf("failures: %d\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
