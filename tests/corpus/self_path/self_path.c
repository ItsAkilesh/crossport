/*
 * File: tests/corpus/self_path/self_path.c
 * Purpose: The path a program was started by (argv[0]) can be statted, tested for execute access, resolved and opened
 * Author: Akilesh
 * Date: 2026-12-04
 *
 * cmake finds its data directory from argv[0] this way. Prints only whether each step works, since the path differs between machines.
 * The test is meaningful when started by an absolute path, as the corpus runner does.
 */

#define _GNU_SOURCE
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

static int g_failures;

static void expect(int condition, const char *what)
{
    printf("%s: %s\n", what, condition ? "ok" : "FAILED");
    g_failures += !condition;
}

int main(int argc, char **argv)
{
    struct stat by_name;
    struct stat by_proc;
    char resolved[PATH_MAX];
    (void)argc;
    expect(argv[0][0] == '/' || (argv[0][0] != '\0' && argv[0][1] == ':'), "argv[0] is an absolute path");
    expect(stat(argv[0], &by_name) == 0 && S_ISREG(by_name.st_mode), "argv[0] names a regular file");
    expect(access(argv[0], X_OK) == 0, "argv[0] can be executed");
    expect(realpath(argv[0], resolved) != NULL, "argv[0] can be resolved");
    int fd = open(argv[0], O_RDONLY);
    expect(fd >= 0, "argv[0] can be opened");
    if (fd >= 0) {
        close(fd);
    }
    expect(stat("/proc/self/exe", &by_proc) == 0 && by_proc.st_size == by_name.st_size, "it is the same file as /proc/self/exe");
    printf("failures: %d\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
