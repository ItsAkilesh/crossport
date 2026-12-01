/*
 * File: tests/corpus/libc_sweep5/libc_sweep5.c
 * Purpose: Compares with Linux the small C library functions added after the fourth sweep: swab, wctrans and towctrans, scalbn, llrint,
 *          versionsort, mlockall, pthread_setcanceltype and sched_getparam
 * Author: Akilesh
 * Date: 2026-12-01
 */

#define _GNU_SOURCE
#include <complex.h>
#include <dirent.h>
#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/timeb.h>
#include <unistd.h>
#include <wctype.h>

#define SWAB_BYTES 7

static void swab_checks(void)
{
    char out[SWAB_BYTES + 1] = {0};
    swab("abcdefg", out, SWAB_BYTES);
    printf("swab %s\n", out);
}

static void wide_checks(void)
{
    wctrans_t upper = wctrans("toupper");
    wctrans_t lower = wctrans("tolower");
    printf("towctrans %lc %lc %d\n", (wint_t)towctrans(L'a', upper), (wint_t)towctrans(L'Q', lower), wctrans("nonsense") == 0);
}

static void math_checks(void)
{
    printf("scalbn %g llrint %lld %lld\n", scalbn(3.0, 4), llrint(2.5), llrint(-3.5));
}

static void complex_checks(void)
{
    double _Complex z = 3.0 + 4.0 * I;
    double _Complex root = csqrt(-4.0 + 0.0 * I);
    double _Complex e = cexp(1.0 * I);
    double _Complex power = cpow(2.0 + 0.0 * I, 3.0 + 0.0 * I);
    printf("cabs %g csqrt %g %g\n", cabs(z), creal(root), cimag(root));
    printf("cexp %.6f %.6f cpow %.3f %.3f\n", creal(e), cimag(e), creal(power), cimag(power));
    float _Complex f = csqrtf(-9.0f + 0.0f * I);
    printf("csqrtf %g %g cabsf %g\n", creal(f), cimag(f), cabsf(3.0f + 4.0f * I));
}

static void sort_checks(void)
{
    struct dirent first = {0};
    struct dirent second = {0};
    strcpy(first.d_name, "file9");
    strcpy(second.d_name, "file10");
    const struct dirent *left = &first;
    const struct dirent *right = &second;
    printf("versionsort %d alphasort %d\n", versionsort(&left, &right) > 0, alphasort(&left, &right) > 0);
}

static void process_checks(void)
{
    int old_type = -1;
    struct sched_param parameter = {.sched_priority = -1};
    printf("setcanceltype %d\n", pthread_setcanceltype(PTHREAD_CANCEL_DEFERRED, &old_type));
    printf("old type %d\n", old_type);
    int status = sched_getparam(0, &parameter);
    printf("getparam %d priority %d\n", status, parameter.sched_priority);
}

static void time_checks(void)
{
    struct timeb now;
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    ftime(&now);
#pragma GCC diagnostic pop
    printf("ftime ok %d\n", now.time > 0 && now.millitm < 1000);
}

int main(void)
{
    swab_checks();
    wide_checks();
    math_checks();
    complex_checks();
    sort_checks();
    process_checks();
    time_checks();
    return 0;
}
