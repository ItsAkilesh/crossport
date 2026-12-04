/*
 * File: shim/complex_math.c
 * Purpose: The C99 complex math functions (cabs, cexp, clog, cpow, csin, ccos, csqrt and their float forms), and long double forms with Linux's argument and result passing
 * Author: Akilesh
 * Date: 2026-12-04
 *
 * Found by the fourth sweep: ImageMagick's convert needs cabs and gnuplot needs six more. Under the System V convention a double complex argument
 * travels in two SSE registers and a double complex result comes back in xmm0 and xmm1; the compiler does that for a LIBC_FN function, and
 * mingw's own implementation does the arithmetic.
 */

#include <complex.h>
#include <math.h>

#include "libc_abi.h"

LIBC_FN double sysv_cabs(double _Complex z)
{
    return cabs(z);
}

LIBC_FN float sysv_cabsf(float _Complex z)
{
    return cabsf(z);
}

LIBC_FN double _Complex sysv_cexp(double _Complex z)
{
    return cexp(z);
}

LIBC_FN double _Complex sysv_clog(double _Complex z)
{
    return clog(z);
}

LIBC_FN double _Complex sysv_csin(double _Complex z)
{
    return csin(z);
}

LIBC_FN double _Complex sysv_ccos(double _Complex z)
{
    return ccos(z);
}

LIBC_FN double _Complex sysv_csqrt(double _Complex z)
{
    return csqrt(z);
}

LIBC_FN double _Complex sysv_cpow(double _Complex base, double _Complex exponent)
{
    return cpow(base, exponent);
}

LIBC_FN float _Complex sysv_cexpf(float _Complex z)
{
    return cexpf(z);
}

LIBC_FN float _Complex sysv_clogf(float _Complex z)
{
    return clogf(z);
}

LIBC_FN float _Complex sysv_csinf(float _Complex z)
{
    return csinf(z);
}

LIBC_FN float _Complex sysv_ccosf(float _Complex z)
{
    return ccosf(z);
}

LIBC_FN float _Complex sysv_csqrtf(float _Complex z)
{
    return csqrtf(z);
}

/* A long double complex argument travels in memory and the result comes back in st0 and st1; the compiler arranges that. */
LIBC_FN long double sysv_cabsl(long double _Complex z)
{
    return cabsl(z);
}

LIBC_FN long double _Complex sysv_cexpl(long double _Complex z)
{
    return cexpl(z);
}

LIBC_FN long double _Complex sysv_clogl(long double _Complex z)
{
    return clogl(z);
}

LIBC_FN long double _Complex sysv_csinl(long double _Complex z)
{
    return csinl(z);
}

LIBC_FN long double _Complex sysv_ccosl(long double _Complex z)
{
    return ccosl(z);
}

LIBC_FN long double _Complex sysv_csqrtl(long double _Complex z)
{
    return csqrtl(z);
}

LIBC_FN long double _Complex sysv_cpowl(long double _Complex base, long double _Complex exponent)
{
    return cpowl(base, exponent);
}
