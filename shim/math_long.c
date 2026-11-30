/*
 * File: shim/math_long.c
 * Purpose: The long double (x87, 80-bit) math library: the l-suffixed functions, which mingw's runtime provides, with Linux's argument and result types
 * Author: Akilesh
 * Date: 2026-11-29
 *
 * Found by the fourth application sweep: ksh imports about sixty of them. A long double is passed and returned in x87 registers or memory
 * under the System V convention; the compiler handles that for a LIBC_FN function, and the work is done by mingw's own implementation. Functions whose
 * Windows types differ (a 32-bit long for lrintl and lroundl) are written out.
 */

#include <math.h>

#include "libc_abi.h"

typedef long double LongDouble;

#define MATH1(name) LIBC_FN LongDouble sysv_##name(LongDouble x) { return name(x); }
#define MATH2(name) LIBC_FN LongDouble sysv_##name(LongDouble x, LongDouble y) { return name(x, y); }

MATH1(acosl) MATH1(asinl) MATH1(atanl) MATH1(acoshl) MATH1(asinhl) MATH1(atanhl) MATH1(cosl) MATH1(sinl) MATH1(tanl) MATH1(coshl)
MATH1(sinhl) MATH1(tanhl) MATH1(cbrtl) MATH1(ceill) MATH1(floorl) MATH1(truncl) MATH1(rintl) MATH1(nearbyintl) MATH1(erfl) MATH1(erfcl)
MATH1(exp2l) MATH1(expm1l) MATH1(fabsl) MATH1(lgammal) MATH1(tgammal) MATH1(log10l) MATH1(log1pl) MATH1(log2l) MATH1(logbl)
MATH2(atan2l) MATH2(copysignl) MATH2(fdiml) MATH2(fmaxl) MATH2(fminl) MATH2(fmodl) MATH2(hypotl) MATH2(nextafterl) MATH2(powl)
MATH2(remainderl)

LIBC_FN LongDouble sysv_exp10l(LongDouble x)
{
    return powl(10.0L, x);
}

LIBC_FN LongDouble sysv_fmal(LongDouble x, LongDouble y, LongDouble z)
{
    return fmal(x, y, z);
}

LIBC_FN LongDouble sysv_scalbnl(LongDouble x, int exponent)
{
    return scalbnl(x, exponent);
}

LIBC_FN LongDouble sysv_scalblnl(LongDouble x, int64_t exponent)
{
    return scalbnl(x, exponent > INT32_MAX ? INT32_MAX : (exponent < INT32_MIN ? INT32_MIN : (int)exponent));
}

LIBC_FN LongDouble sysv_remquol(LongDouble x, LongDouble y, int *quotient)
{
    return remquol(x, y, quotient);
}

LIBC_FN int sysv_ilogbl(LongDouble x)
{
    return ilogbl(x);
}

/* The Windows long is 32 bits; Linux's is 64, so these go through the long long forms. */
LIBC_FN int64_t sysv_lrintl(LongDouble x)
{
    return llrintl(x);
}

LIBC_FN int64_t sysv_llrintl(LongDouble x)
{
    return llrintl(x);
}

LIBC_FN int64_t sysv_lroundl(LongDouble x)
{
    return llroundl(x);
}

LIBC_FN int64_t sysv_llroundl(LongDouble x)
{
    return llroundl(x);
}

/* glibc's older classification names: finitel is non-zero for a finite value, isinfl is 1 or -1 for an infinity, isnanl non-zero for a NaN. */
LIBC_FN int sysv_finitel(LongDouble x)
{
    return isfinite(x) ? 1 : 0;
}

LIBC_FN int sysv_isinfl(LongDouble x)
{
    return isinf(x) ? (x < 0 ? -1 : 1) : 0;
}

LIBC_FN int sysv_isnanl(LongDouble x)
{
    return isnan(x) ? 1 : 0;
}

/* Bessel functions: mingw has them for double only, so the long double versions are computed at double precision. */
LIBC_FN LongDouble sysv_j0l(LongDouble x)
{
    return (LongDouble)_j0((double)x);
}

LIBC_FN LongDouble sysv_j1l(LongDouble x)
{
    return (LongDouble)_j1((double)x);
}

LIBC_FN LongDouble sysv_jnl(int order, LongDouble x)
{
    return (LongDouble)_jn(order, (double)x);
}

LIBC_FN LongDouble sysv_y0l(LongDouble x)
{
    return (LongDouble)_y0((double)x);
}

LIBC_FN LongDouble sysv_y1l(LongDouble x)
{
    return (LongDouble)_y1((double)x);
}

LIBC_FN LongDouble sysv_ynl(int order, LongDouble x)
{
    return (LongDouble)_yn(order, (double)x);
}
