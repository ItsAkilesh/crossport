/*
 * File: shim/float128_math.c
 * Purpose: The _Float128 math library (the f128-suffixed functions) with Linux's argument and result types
 * Author: Akilesh
 * Date: 2026-12-04
 *
 * Found by the application sweep: ffmpeg imports thirty-eight of them. A _Float128 travels in an SSE register under the System V convention and the
 * compiler does that for a LIBC_FN function. mingw has no quad-precision math, so the transcendental functions are computed in long double (64 bits of
 * mantissa) and widened; the rounding functions, which must be exact for values with more than 64 significant bits, work on the quad bits directly.
 */

#include <complex.h>
#include <math.h>
#include <stdint.h>

#include "libc_abi.h"

typedef __float128 Quad;
typedef long double LongDouble;
typedef unsigned __int128 QuadBits;

#define QUAD1(name, impl) LIBC_FN Quad sysv_##name(Quad x) { return (Quad)impl((LongDouble)x); }
#define QUAD2(name, impl) LIBC_FN Quad sysv_##name(Quad x, Quad y) { return (Quad)impl((LongDouble)x, (LongDouble)y); }

#define MANTISSA_BITS 112
#define EXPONENT_MASK 0x7fff
#define EXPONENT_BIAS 16383
#define SIGN_SHIFT 127
#define INTEGER_PART_LIMIT MANTISSA_BITS

QUAD1(acosf128, acosl) QUAD1(acoshf128, acoshl) QUAD1(asinf128, asinl) QUAD1(asinhf128, asinhl) QUAD1(atanf128, atanl) QUAD1(atanhf128, atanhl)
QUAD1(cosf128, cosl) QUAD1(coshf128, coshl) QUAD1(sinf128, sinl) QUAD1(sinhf128, sinhl) QUAD1(tanf128, tanl) QUAD1(tanhf128, tanhl)
QUAD1(expf128, expl) QUAD1(exp2f128, exp2l) QUAD1(expm1f128, expm1l) QUAD1(logf128, logl) QUAD1(log2f128, log2l) QUAD1(log10f128, log10l)
QUAD1(log1pf128, log1pl) QUAD1(sqrtf128, sqrtl) QUAD1(cbrtf128, cbrtl) QUAD1(erff128, erfl) QUAD1(erfcf128, erfcl) QUAD1(lgammaf128, lgammal)
QUAD1(tgammaf128, tgammal) QUAD1(fabsf128, fabsl) QUAD1(logbf128, logbl)
QUAD2(atan2f128, atan2l) QUAD2(powf128, powl) QUAD2(fmodf128, fmodl) QUAD2(hypotf128, hypotl) QUAD2(remainderf128, remainderl)
QUAD2(fdimf128, fdiml) QUAD2(fmaxf128, fmaxl) QUAD2(fminf128, fminl) QUAD2(nextafterf128, nextafterl)

static QuadBits bits_of(Quad value)
{
    union {
        Quad quad;
        QuadBits bits;
    } view = {.quad = value};
    return view.bits;
}

static Quad quad_of(QuadBits bits)
{
    union {
        Quad quad;
        QuadBits bits;
    } view = {.bits = bits};
    return view.quad;
}

/* The unbiased exponent, or a value past the mantissa for infinities and NaNs. */
static int exponent_of(QuadBits bits)
{
    return (int)((bits >> MANTISSA_BITS) & EXPONENT_MASK) - EXPONENT_BIAS;
}

static QuadBits sign_of(QuadBits bits)
{
    return bits & ((QuadBits)1 << SIGN_SHIFT);
}

/* Drops the fraction. Magnitudes below one become a zero with the sign of the input. */
LIBC_FN Quad sysv_truncf128(Quad x)
{
    QuadBits bits = bits_of(x);
    int exponent = exponent_of(bits);
    if (exponent >= INTEGER_PART_LIMIT) {
        return x;
    }
    if (exponent < 0) {
        return quad_of(sign_of(bits));
    }
    QuadBits fraction_mask = ((QuadBits)1 << (INTEGER_PART_LIMIT - exponent)) - 1;
    return quad_of(bits & ~fraction_mask);
}

static Quad with_sign_of(Quad magnitude, Quad source)
{
    QuadBits bits = bits_of(magnitude);
    return quad_of((bits & ~((QuadBits)1 << SIGN_SHIFT)) | sign_of(bits_of(source)));
}

LIBC_FN Quad sysv_floorf128(Quad x)
{
    Quad whole = sysv_truncf128(x);
    Quad result = (x < 0 && whole != x) ? whole - 1 : whole;
    return result == 0 ? with_sign_of(result, x) : result;
}

LIBC_FN Quad sysv_ceilf128(Quad x)
{
    Quad whole = sysv_truncf128(x);
    Quad result = (x > 0 && whole != x) ? whole + 1 : whole;
    return result == 0 ? with_sign_of(result, x) : result;
}

/* Halfway cases round away from zero. */
LIBC_FN Quad sysv_roundf128(Quad x)
{
    Quad whole = sysv_truncf128(x);
    Quad fraction = x - whole;
    Quad half = 0.5;
    Quad result = whole;
    if (fraction >= half) {
        result = whole + 1;
    } else if (fraction <= -half) {
        result = whole - 1;
    }
    return result == 0 ? with_sign_of(result, x) : result;
}

/* Halfway cases round to the even neighbour, the default rounding mode. */
LIBC_FN Quad sysv_rintf128(Quad x)
{
    Quad whole = sysv_truncf128(x);
    Quad fraction = x - whole;
    Quad half = 0.5;
    Quad step = x < 0 ? -1 : 1;
    Quad magnitude = fraction < 0 ? -fraction : fraction;
    Quad result = whole;
    if (magnitude > half || (magnitude == half && sysv_fmodf128(whole, 2) != 0)) {
        result = whole + step;
    }
    return result == 0 ? with_sign_of(result, x) : result;
}

LIBC_FN Quad sysv_nearbyintf128(Quad x)
{
    return sysv_rintf128(x);
}

LIBC_FN Quad sysv_copysignf128(Quad x, Quad y)
{
    return with_sign_of(x, y);
}

LIBC_FN Quad sysv_fmaf128(Quad x, Quad y, Quad z)
{
    return x * y + z;
}

LIBC_FN Quad sysv_ldexpf128(Quad x, int exponent)
{
    return (Quad)scalbnl((LongDouble)x, exponent);
}

LIBC_FN Quad sysv_scalbnf128(Quad x, int exponent)
{
    return (Quad)scalbnl((LongDouble)x, exponent);
}

LIBC_FN Quad sysv_frexpf128(Quad x, int *exponent)
{
    return (Quad)frexpl((LongDouble)x, exponent);
}

LIBC_FN int sysv_ilogbf128(Quad x)
{
    return ilogbl((LongDouble)x);
}

/* The Windows long is 32 bits; Linux's is 64, so these return the 64-bit forms. */
LIBC_FN int64_t sysv_lroundf128(Quad x)
{
    return (int64_t)sysv_roundf128(x);
}

LIBC_FN int64_t sysv_llroundf128(Quad x)
{
    return (int64_t)sysv_roundf128(x);
}

LIBC_FN int64_t sysv_lrintf128(Quad x)
{
    return (int64_t)sysv_rintf128(x);
}

LIBC_FN int64_t sysv_llrintf128(Quad x)
{
    return (int64_t)sysv_rintf128(x);
}

/* mingw has the Bessel functions for double only. */
LIBC_FN Quad sysv_j0f128(Quad x)
{
    return (Quad)_j0((double)x);
}

LIBC_FN Quad sysv_j1f128(Quad x)
{
    return (Quad)_j1((double)x);
}

LIBC_FN Quad sysv_jnf128(int order, Quad x)
{
    return (Quad)_jn(order, (double)x);
}

LIBC_FN Quad sysv_y0f128(Quad x)
{
    return (Quad)_y0((double)x);
}

LIBC_FN Quad sysv_y1f128(Quad x)
{
    return (Quad)_y1((double)x);
}

LIBC_FN Quad sysv_ynf128(int order, Quad x)
{
    return (Quad)_yn(order, (double)x);
}

/* mingw has no quad complex type. System V passes and returns a _Float128 _Complex in memory, which is how a struct of two quads travels. */
typedef struct {
    Quad real;
    Quad imag;
} QuadComplex;

typedef long double _Complex LongComplex;

static LongComplex narrow(QuadComplex z)
{
    LongComplex result;
    __real__ result = (LongDouble)z.real;
    __imag__ result = (LongDouble)z.imag;
    return result;
}

static QuadComplex widen(LongComplex z)
{
    QuadComplex result = {.real = (Quad)creall(z), .imag = (Quad)cimagl(z)};
    return result;
}

LIBC_FN Quad sysv_cabsf128(QuadComplex z)
{
    return (Quad)cabsl(narrow(z));
}

LIBC_FN Quad sysv_cargf128(QuadComplex z)
{
    return (Quad)cargl(narrow(z));
}

LIBC_FN QuadComplex sysv_cexpf128(QuadComplex z)
{
    return widen(cexpl(narrow(z)));
}

LIBC_FN QuadComplex sysv_clogf128(QuadComplex z)
{
    return widen(clogl(narrow(z)));
}

LIBC_FN QuadComplex sysv_csinf128(QuadComplex z)
{
    return widen(csinl(narrow(z)));
}

LIBC_FN QuadComplex sysv_ccosf128(QuadComplex z)
{
    return widen(ccosl(narrow(z)));
}

LIBC_FN QuadComplex sysv_csqrtf128(QuadComplex z)
{
    return widen(csqrtl(narrow(z)));
}

LIBC_FN QuadComplex sysv_cpowf128(QuadComplex base, QuadComplex exponent)
{
    return widen(cpowl(narrow(base), narrow(exponent)));
}

LIBC_FN Quad sysv_crealf128(QuadComplex z)
{
    return z.real;
}

LIBC_FN Quad sysv_cimagf128(QuadComplex z)
{
    return z.imag;
}

LIBC_FN QuadComplex sysv_conjf128(QuadComplex z)
{
    QuadComplex result = {.real = z.real, .imag = -z.imag};
    return result;
}
