/*
 * File: tests/corpus/libc_sweep4/libc_sweep4.c
 * Purpose: Compares with Linux the functions the fourth application sweep found missing: long double math, wide-string conversions,
 *          barriers, gnu_dev_* macros, catgets fallbacks, preadv and the fts directory walk
 * Author: Akilesh
 * Date: 2026-11-29
 */

#define _GNU_SOURCE
#include <fcntl.h>
#include <fts.h>
#include <math.h>
#include <nl_types.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/uio.h>
#include <unistd.h>
#include <wchar.h>

#define THREAD_COUNT 3
#define PRINT_DIGITS 12

static pthread_barrier_t barrier;
static int arrived;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static void print_long(const char *name, long double value)
{
    printf("%s %.*Lg\n", name, PRINT_DIGITS, value);
}

static void math_checks(void)
{
    print_long("sinl", sinl(1.0L));
    print_long("cosl", cosl(1.0L));
    print_long("atan2l", atan2l(1.0L, 2.0L));
    print_long("powl", powl(2.0L, 10.5L));
    print_long("log2l", log2l(1024.0L));
    print_long("cbrtl", cbrtl(27.0L));
    print_long("hypotl", hypotl(3.0L, 4.0L));
    print_long("floorl", floorl(-2.5L));
    print_long("fmodl", fmodl(10.0L, 3.0L));
    print_long("scalbnl", scalbnl(3.0L, 4));
    printf("lroundl %ld ilogbl %d\n", lroundl(2.5L), ilogbl(1000.0L));
}

static void wide_checks(void)
{
    wchar_t *end;
    printf("wcstol %ld\n", wcstol(L"  -123abc", &end, 10));
    printf("rest %ls\n", end);
    printf("wcstoul %lu\n", wcstoul(L"ff", NULL, 16));
    printf("wcstoll %lld\n", wcstoll(L"9000000000", NULL, 10));
    printf("wcstod %g\n", wcstod(L"2.5e2xyz", &end));
    printf("wcscasecmp %d %d\n", wcscasecmp(L"Hello", L"hELLO") == 0, wcsncasecmp(L"abcd", L"ABCE", 3) == 0);
}

static void *worker(void *argument)
{
    (void)argument;
    pthread_mutex_lock(&lock);
    arrived++;
    pthread_mutex_unlock(&lock);
    pthread_barrier_wait(&barrier);
    return NULL;
}

static void barrier_checks(void)
{
    pthread_t threads[THREAD_COUNT];
    pthread_barrier_init(&barrier, NULL, THREAD_COUNT + 1);
    for (int i = 0; i < THREAD_COUNT; i++) {
        pthread_create(&threads[i], NULL, worker, NULL);
    }
    pthread_barrier_wait(&barrier);
    for (int i = 0; i < THREAD_COUNT; i++) {
        pthread_join(threads[i], NULL);
    }
    pthread_barrier_destroy(&barrier);
    printf("barrier arrived %d\n", arrived);
}

static void device_checks(void)
{
    dev_t device = makedev(8, 17);
    printf("major %u minor %u\n", major(device), minor(device));
}

static void catalog_checks(void)
{
    nl_catd catalog = catopen("no-such-catalog", 0);
    const char *text = catgets(catalog, 1, 1, "default text");
    printf("catgets %s\n", text);
    if (catalog != (nl_catd)-1) {
        catclose(catalog);
    }
}

static void vector_checks(void)
{
    char path[] = "sweep4-vector-XXXXXX";
    int descriptor = mkstemp(path);
    if (descriptor < 0 || write(descriptor, "0123456789", 10) != 10) {
        puts("vector setup failed");
        return;
    }
    char first[3], second[4];
    struct iovec parts[2] = {{first, sizeof first}, {second, sizeof second}};
    ssize_t count = preadv(descriptor, parts, 2, 2);
    printf("preadv %zd %.3s %.4s\n", count, first, second);
    close(descriptor);
    unlink(path);
}

static int by_name(const FTSENT **left, const FTSENT **right)
{
    return strcmp((*left)->fts_name, (*right)->fts_name);
}

static void walk_checks(void)
{
    mkdir("walk", 0755);
    mkdir("walk/sub", 0755);
    FILE *file = fopen("walk/b.txt", "w");
    fputs("b", file);
    fclose(file);
    file = fopen("walk/sub/a.txt", "w");
    fputs("a", file);
    fclose(file);
    char *roots[] = {"walk", NULL};
    FTS *tree = fts_open(roots, FTS_PHYSICAL | FTS_NOCHDIR, by_name);
    for (FTSENT *entry = fts_read(tree); entry != NULL; entry = fts_read(tree)) {
        printf("fts level %d info %d %s\n", (int)entry->fts_level, entry->fts_info, entry->fts_path);
    }
    fts_close(tree);
    unlink("walk/sub/a.txt");
    unlink("walk/b.txt");
    rmdir("walk/sub");
    rmdir("walk");
}

int main(void)
{
    math_checks();
    wide_checks();
    barrier_checks();
    device_checks();
    catalog_checks();
    vector_checks();
    walk_checks();
    return 0;
}
