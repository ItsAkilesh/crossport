/*
 * File: tests/corpus/float128_math/float128_math.c
 * Purpose: The _Float128 math functions (the f128 names ffmpeg imports) and the long double complex functions give Linux's answers
 * Author: Akilesh
 * Date: 2026-12-04
 *
 * Transcendental results are printed to ten significant digits, which any correct implementation shares. The rounding functions are
 * also checked on values that need more than 64 bits of mantissa, where only an exact quad-precision implementation agrees.
 */

#define _GNU_SOURCE
#include <complex.h>
#include <math.h>
#include <stdio.h>

typedef _Float128 Quad;

#define DIGITS "%.10g"

static void show(const char *name, Quad value)
{
    printf("%s = " DIGITS "\n", name, (double)value);
}

static void show_long(const char *name, long double value)
{
    printf("%s = " DIGITS "\n", name, (double)value);
}

static void transcendental(void)
{
    Quad x = 0.75;
    Quad y = 2.5;
    show("sinf128", sinf128(x));
    show("cosf128", cosf128(x));
    show("tanf128", tanf128(x));
    show("asinf128", asinf128(x));
    show("acosf128", acosf128(x));
    show("atanf128", atanf128(x));
    show("atan2f128", atan2f128(x, y));
    show("sinhf128", sinhf128(x));
    show("coshf128", coshf128(x));
    show("tanhf128", tanhf128(x));
    show("asinhf128", asinhf128(y));
    show("acoshf128", acoshf128(y));
    show("atanhf128", atanhf128(x));
    show("expf128", expf128(y));
    show("logf128", logf128(y));
    show("log10f128", log10f128(y));
    show("sqrtf128", sqrtf128(y));
    show("powf128", powf128(y, x));
    show("fmodf128", fmodf128(y, x));
    show("erfcf128", erfcf128(x));
    show("fmaf128", fmaf128(x, y, 1));
    show("jnf128", jnf128(2, y));
    show("ynf128", ynf128(2, y));
}

static void rounding(void)
{
    Quad tiny = 0x1p-80f128;
    Quad big = 0x1p100f128 + 0.5f128;
    show("truncf128 -2.7", truncf128(-2.7f128));
    show("roundf128 2.5", roundf128(2.5f128));
    show("roundf128 -2.5", roundf128(-2.5f128));
    show("copysignf128", copysignf128(3, -0.0f128));
    printf("lroundf128 -7.5 = %ld\n", lroundf128(-7.5f128));
    printf("trunc keeps the integer part of 2^100 + 0.5: %s\n", truncf128(big) == 0x1p100f128 ? "ok" : "FAILED");
    printf("round drops the half of 2^100 + 0.5: %s\n", roundf128(big) == 0x1p100f128 + 1 ? "ok" : "FAILED");
    printf("a value below 2^-64 is not lost by trunc: %s\n", truncf128(1 + tiny) == 1 ? "ok" : "FAILED");
    printf("round of 1 + 2^-80 is 1: %s\n", roundf128(1 + tiny) == 1 ? "ok" : "FAILED");
    printf("trunc of -0.25 keeps its sign: %s\n", signbit(truncf128(-0.25f128)) ? "ok" : "FAILED");
}

static void complex_long(void)
{
    long double _Complex z = 3.0L + 4.0L * I;
    long double _Complex w = 1.0L + 1.0L * I;
    long double _Complex r;
    show_long("cabsl", cabsl(z));
    r = csqrtl(z);
    show_long("csqrtl re", creall(r));
    show_long("csqrtl im", cimagl(r));
    r = cexpl(w);
    show_long("cexpl re", creall(r));
    show_long("cexpl im", cimagl(r));
    r = clogl(z);
    show_long("clogl re", creall(r));
    show_long("clogl im", cimagl(r));
    r = csinl(w);
    show_long("csinl re", creall(r));
    show_long("csinl im", cimagl(r));
    r = ccosl(w);
    show_long("ccosl re", creall(r));
    show_long("ccosl im", cimagl(r));
}

static void complex_quad(void)
{
    _Float128 _Complex z = 3.0f128 + 4.0f128 * I;
    _Float128 _Complex r = csqrtf128(z);
    show("cabsf128", cabsf128(z));
    show("csqrtf128 re", crealf128(r));
    show("csqrtf128 im", cimagf128(r));
    r = cexpf128(z);
    show("cexpf128 re", crealf128(r));
    show("cexpf128 im", cimagf128(r));
}

int main(void)
{
    transcendental();
    rounding();
    complex_long();
    complex_quad();
    return 0;
}
