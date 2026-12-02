/*
 * File: shim/time_internal.h
 * Purpose: glibc's struct tm and the calendar helpers shared by time.c and strftime.c
 * Author: Akilesh
 * Date: 2026-12-01
 */

#ifndef CROSSPORT_TIME_INTERNAL_H
#define CROSSPORT_TIME_INTERNAL_H

#include <stdlib.h>
#include <string.h>

#include "libc_abi.h"

/* glibc's struct tm (56 bytes). */
typedef struct {
    int tm_sec;
    int tm_min;
    int tm_hour;
    int tm_mday;
    int tm_mon;
    int tm_year;
    int tm_wday;
    int tm_yday;
    int tm_isdst;
    int64_t tm_gmtoff;
    const char *tm_zone;
} Tm;

_Static_assert(sizeof(Tm) == 56, "struct tm must match glibc's layout");

int64_t time_days_from_civil(int64_t year, unsigned month, unsigned day);
LIBC_FN Tm *sysv_gmtime_r(const int64_t *timer, Tm *out);
LIBC_FN int64_t sysv_timegm(Tm *tm);

/* timezone.c: the local zone (TZ, else Windows) at a UTC instant, the inverse for wall-clock time, and the tzset variables. */
void shim_zone_fill(int64_t utc, int *is_dst, int64_t *offset, const char **abbreviation);
int64_t shim_utc_from_local(int64_t local_as_utc);
void shim_zone_variables(int64_t *seconds_west, int *has_daylight, const char **standard, const char **daylight);
/* Records the zone in force now for a forked child, which cannot use Windows' zone calls; fork calls it just before cloning. */
void shim_zone_prime(void);

#endif
