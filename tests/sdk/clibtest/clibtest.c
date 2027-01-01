// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026-2027 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file clibtest.c
 * @brief CLIBTEST.EXE: what the DOS64 C Library Reference says of the C library on DOS64.
 *
 * Checks the behaviour the book describes where ISO C lets the system choose, and LLVM libc's that DOS64 patches:
 * getenv() without regard to case, strcoll_l() in strcoll()'s order, text streams' CR LF, rename() over a file, UTF-8
 * conversions, the "C" locale, errno's messages, printf()'s conversions, rand()'s period and strftime()'s zone, and
 * the math functions' NaNs, signed zeros, overflows in every rounding mode and bfloat16 declarations, and exit() writing
 * what the streams hold.
 * Ends with how many checks failed.
 */

#include <complex.h>
#include <errno.h>
#include <fenv.h>
#include <float.h>
#include <limits.h>
#include <locale.h>
#include <math.h>
#include <stdbit.h>
#include <stdfix.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

#include <dos64.h>
#include <dos64/stdio.h>
#include <dos64/stdlib.h>

static int failures;

static void check(const char *what, int ok)
{
    printf("%-48s %s\n", what, ok ? "ok" : "FAILED");

    if(!ok) failures++;
}

/** What CLIBTEST EXIT does: leaves text in stdout's buffer, with no newline, and in that of a file it does not close. */
static int leave_unflushed(void)
{
    FILE *file = fopen("HELD.TXT", "w");

    if(file) fputs("held", file);
    printf("printed");

    return file == NULL;
}

/** Reads FILE's bytes as they are, into @p data; their number. */
static size_t bytes_of(const char *path, char *data, size_t size)
{
    FILE  *file = fopen(path, "rb");
    size_t got  = file ? fread(data, 1, size, file) : 0;

    if(file) fclose(file);

    return got;
}

// The checks read the floating-point environment: the compiler must not compute their calls itself, nor leave them out.
#pragma STDC FENV_ACCESS ON

/** Where FE() puts each result, so that the call is made. */
static volatile long double sink;

/** Clears the exceptions and errno, evaluates @p e, and gives the exceptions it raised. */
#define FE(e) (feclearexcept(FE_ALL_EXCEPT), errno = 0, sink = (e), fetestexcept(FE_ALL_EXCEPT))

/** The floating-point environment and complex numbers (libc patch 0021). */
static void fenv_checks(void)
{
    feclearexcept(FE_ALL_EXCEPT);
    fesetexcept(FE_INVALID);
    fesetexcept(FE_INEXACT);
    check("fesetexcept keeps the other flags", fetestexcept(FE_INVALID | FE_INEXACT) == (FE_INVALID | FE_INEXACT));
    feclearexcept(FE_ALL_EXCEPT);
    fesetexcept(FE_OVERFLOW);
    {
        fexcept_t flags = FE_INVALID;
        fesetexceptflag(&flags, FE_INVALID | FE_DIVBYZERO);
        check("fesetexceptflag leaves flags outside excepts", fetestexcept(FE_OVERFLOW) == FE_OVERFLOW);
        check("fesetexceptflag sets the flags named", fetestexcept(FE_INVALID | FE_DIVBYZERO) == FE_INVALID);
    }
    feclearexcept(FE_ALL_EXCEPT);
    fesetexcept(FE_DIVBYZERO);
    {
        fexcept_t flags = FE_INVALID | FE_OVERFLOW;
        check("fetestexceptflag gives *flagp & excepts",
              fetestexceptflag(&flags, FE_INVALID | FE_DIVBYZERO) == FE_INVALID);
    }
    feclearexcept(FE_ALL_EXCEPT);
    check("cproj(inf + 0i) has +0", !signbit(cimag(cproj(CMPLX(INFINITY, 0.0)))));
    check("cproj(1 - inf i) has -0", signbit(cimag(cproj(CMPLX(1.0, -INFINITY)))));
}

/** The math functions' errors and exceptions (libc patch 0023 and DOS64's sinh, cosh and erfc). */
static void math_checks(void)
{
    check("nearbyint raises no FE_INEXACT", FE(nearbyint(2.5)) == 0);
    check("rint of an integer raises nothing", FE(rint(2.0)) == 0);
    check("rint(2.5) raises FE_INEXACT", FE(rint(2.5)) == FE_INEXACT);
    check("lrint(2.0) raises nothing", FE(lrint(2.0)) == 0);
    check("logb(INFINITY) raises nothing", FE(logb(INFINITY)) == 0);
    check("remainder(1, 0) is EDOM with FE_INVALID", (FE(remainder(1.0, 0.0)) & FE_INVALID) && errno == EDOM);
    {
        int quotient = 77;
        errno        = 0;
        check("remquo(INFINITY, 2) is EDOM and stores 0",
              isnan(remquo(INFINITY, 2.0, &quotient)) && errno == EDOM && quotient == 0);
    }
    check("sqrt(-1) is EDOM with FE_INVALID", (FE(sqrt(-1.0)) & FE_INVALID) && errno == EDOM);
    check("fsqrt(-1) is EDOM with FE_INVALID", (FE(fsqrt(-1.0)) & FE_INVALID) && errno == EDOM);
    errno = 0;
    check("pow(10, 400) sets ERANGE", pow(10.0, 400.0) == HUGE_VAL && errno == ERANGE);
    check("pow(10, 1e300) is +inf", pow(10.0, 1e300) == INFINITY);
    errno = 0;
    check("pow(10, -1e300) is 0 with ERANGE", pow(10.0, -1e300) == 0.0 && errno == ERANGE);
    check("pow(1e-200, -2) overflows", FE(pow(1e-200, -2.0)) == (FE_OVERFLOW | FE_INEXACT) && errno == ERANGE);
    errno = 0;
    check("pow(-4, 0.5) is EDOM", isnan(pow(-4.0, 0.5)) && errno == EDOM);
    errno = 0;
    check("hypot(1.5e308, 1.5e308) sets ERANGE", isinf(hypot(1.5e308, 1.5e308)) && errno == ERANGE);
    errno = 0;
    check("hypotf(3e38, 3e38) sets ERANGE", isinf(hypotf(3e38f, 3e38f)) && errno == ERANGE);
    check("ffma rounds once when z is 0", ffma(0x1.00000dc4p+0, 0x1.ffffe678015f8p-1, 0.0) == 0x1.000002p+0f);
    check("ffma(-1e-200, 1e-200, 0) is -0", signbit(ffma(-1e-200, 1e-200, 0.0)));
    check("exp2m1f(-30) raises only FE_INEXACT", FE(exp2m1f(-30.0f)) == FE_INEXACT && errno == 0);
    errno = 0;
    check("tanpif(0.5) is a pole error: ERANGE", isinf(tanpif(0.5f)) && errno == ERANGE);
    errno = 0;
    check("sinh(710.6) sets ERANGE", sinh(710.6) == HUGE_VAL && errno == ERANGE);
    errno = 0;
    check("cosh(-1000) sets ERANGE", cosh(-1000.0) == HUGE_VAL && errno == ERANGE);
    check("erfc(26.6) is subnormal, not 0", erfc(26.6) > 0 && erfc(26.6) < DBL_MIN);
    errno = 0;
    check("erfc(28) is 0 with ERANGE", erfc(28.0) == 0 && errno == ERANGE);
}

/** The exceptions the last call of minmax() raised. */
static int raised;

/** Gives @p f(x, y), with the exceptions it raised in raised: before the result is read, which may raise them too. */
static double minmax(double (*f)(double, double), double x, double y)
{
    feclearexcept(FE_ALL_EXCEPT);

    double result = f(x, y);

    raised = fetestexcept(FE_ALL_EXCEPT);
    return result;
}

/** The maximum and minimum functions: IEEE 754's NaNs and signed zeros (libc patch 0026). */
static void minmax_checks(void)
{
    const double snan = __builtin_nans(""), qnan = __builtin_nan("");
    double       r;

    r = minmax(fmaximum, snan, 1.0);
    check("fmaximum(sNaN, 1) is a quiet NaN, FE_INVALID", raised == FE_INVALID && isnan(r) && !issignaling(r));
    r = minmax(fminimum, 1.0, snan);
    check("fminimum(1, sNaN) is a quiet NaN, FE_INVALID", raised == FE_INVALID && isnan(r) && !issignaling(r));
    r = minmax(fmaximum_mag, snan, 1.0);
    check("fmaximum_mag(sNaN, 1) is a quiet NaN", raised == FE_INVALID && isnan(r) && !issignaling(r));
    r = minmax(fminimum_mag, 1.0, snan);
    check("fminimum_mag(1, sNaN) is a quiet NaN", raised == FE_INVALID && isnan(r) && !issignaling(r));
    r = minmax(fmaximum, qnan, 1.0);
    check("fmaximum(NaN, 1) is the NaN, raising nothing", raised == 0 && isnan(r));
    r = minmax(fmaximum_mag, 1.0, qnan);
    check("fmaximum_mag(1, NaN) is the NaN, raising nothing", raised == 0 && isnan(r));
    r = minmax(fmaximum_num, qnan, 1.0);
    check("fmaximum_num(NaN, 1) is 1, raising nothing", raised == 0 && r == 1.0);
    r = minmax(fminimum_mag_num, snan, 1.0);
    check("fminimum_mag_num(sNaN, 1) is 1, FE_INVALID", raised == FE_INVALID && r == 1.0);

    {
        feclearexcept(FE_ALL_EXCEPT);
        float f = fmaximumf(__builtin_nansf(""), 1.0f);
        check("fmaximumf(sNaN, 1) is a quiet NaN, FE_INVALID",
              fetestexcept(FE_ALL_EXCEPT) == FE_INVALID && isnan(f) && !issignaling(f));
        feclearexcept(FE_ALL_EXCEPT);
        _Float16 h = fminimumf16(1.0f16, __builtin_nansf16(""));
        check("fminimumf16(1, sNaN) is a quiet NaN, FE_INVALID",
              fetestexcept(FE_ALL_EXCEPT) == FE_INVALID && issignalingf16(h) == 0 && h != h);
    }

    // +0 is greater than -0, in every order and every family.
    double (*const greater[])(double, double) = {fmax, fmaximum, fmaximum_num, fmaximum_mag, fmaximum_mag_num};
    double (*const smaller[])(double, double) = {fmin, fminimum, fminimum_num, fminimum_mag, fminimum_mag_num};
    int zeros                                 = 1;

    for(int i = 0; i < 5; i++)
        zeros &= !signbit(greater[i](-0.0, 0.0)) && !signbit(greater[i](0.0, -0.0)) && signbit(smaller[i](-0.0, 0.0)) &&
                 signbit(smaller[i](0.0, -0.0));

    check("+0 is greater than -0 for every max and min", zeros);
    check("fmaximumf and fminimuml take +0 over -0",
          !signbit(fmaximumf(-0.0f, 0.0f)) && signbit(fminimuml(0.0L, -0.0L)) && !signbit(fmaximuml(-0.0L, 0.0L)));
    check("fmaximumf16 and fminimum_magf16 take +0 over -0",
          !signbit((float)fmaximumf16(-0.0f16, 0.0f16)) && signbit((float)fminimum_magf16(0.0f16, -0.0f16)));
    check("fmaximum_mag(-3, 3) is 3, fminimum_mag(3, -3) -3",
          fmaximum_mag(-3.0, 3.0) == 3.0 && fminimum_mag(3.0, -3.0) == -3.0);
}

/** The results that overflow or underflow in every rounding mode: exp's family, ldexp and fma (libc patch 0027). */
static void overflow_checks(void)
{
    int excepts;

    fesetround(FE_DOWNWARD);
    excepts = FE(exp(1000.0));
    fesetround(FE_TONEAREST);
    check("exp(1000) rounding down: DBL_MAX, ERANGE", sink == DBL_MAX && (excepts & FE_OVERFLOW) && errno == ERANGE);
    fesetround(FE_TOWARDZERO);
    excepts = FE(expf(100.0f));
    fesetround(FE_TONEAREST);
    check("expf(100) toward zero: FLT_MAX, ERANGE", sink == FLT_MAX && (excepts & FE_OVERFLOW) && errno == ERANGE);
    fesetround(FE_TOWARDZERO);
    excepts = FE(exp2(1500.0));
    fesetround(FE_TONEAREST);
    check("exp2(1500) toward zero: DBL_MAX, ERANGE", sink == DBL_MAX && (excepts & FE_OVERFLOW) && errno == ERANGE);
    fesetround(FE_DOWNWARD);
    excepts = FE(expm1(1000.0));
    fesetround(FE_TONEAREST);
    check("expm1(1000) rounding down: DBL_MAX, ERANGE", sink == DBL_MAX && (excepts & FE_OVERFLOW) && errno == ERANGE);
    fesetround(FE_TOWARDZERO);
    excepts = FE(expf16(12.0f16));
    fesetround(FE_TONEAREST);
    check("expf16(12) toward zero: 65504, ERANGE", sink == 65504.0L && (excepts & FE_OVERFLOW) && errno == ERANGE);
    fesetround(FE_TOWARDZERO);
    excepts = FE(ldexp(1.0, 5000));
    fesetround(FE_TONEAREST);
    check("ldexp(1, 5000) toward zero: DBL_MAX, ERANGE", sink == DBL_MAX && (excepts & FE_OVERFLOW) && errno == ERANGE);
    fesetround(FE_TOWARDZERO);
    excepts = FE(fma(DBL_MAX, 2.0, 0.0));
    fesetround(FE_TONEAREST);
    check("fma(DBL_MAX, 2, 0) toward zero: DBL_MAX, ERANGE",
          sink == DBL_MAX && (excepts & FE_OVERFLOW) && errno == ERANGE);
    fesetround(FE_UPWARD);
    excepts = FE(exp(-1000.0));
    fesetround(FE_TONEAREST);
    check("exp(-1000) rounding up: the least subnormal", sink == 0x1p-1074 && (excepts & FE_UNDERFLOW));
}

/** fdim's overflows, in every rounding mode (libc patch 0028). */
static void fdim_checks(void)
{
    int excepts = FE(fdim(DBL_MAX, -DBL_MAX));

    check("fdim(DBL_MAX, -DBL_MAX) overflows: ERANGE", isinf(sink) && (excepts & FE_OVERFLOW) && errno == ERANGE);
    excepts = FE(fdimf(FLT_MAX, -FLT_MAX));
    check("fdimf(FLT_MAX, -FLT_MAX) overflows: ERANGE", isinf(sink) && (excepts & FE_OVERFLOW) && errno == ERANGE);
    excepts = FE(fdiml(LDBL_MAX, -LDBL_MAX));
    check("fdiml(LDBL_MAX, -LDBL_MAX) overflows: ERANGE", isinf(sink) && (excepts & FE_OVERFLOW) && errno == ERANGE);
    excepts = FE(fdimf16(65504.0f16, -65504.0f16));
    check("fdimf16(65504, -65504) overflows: ERANGE", isinf(sink) && (excepts & FE_OVERFLOW) && errno == ERANGE);
    fesetround(FE_TOWARDZERO);
    excepts = FE(fdim(DBL_MAX, -DBL_MAX));
    fesetround(FE_TONEAREST);
    check("fdim(DBL_MAX, -DBL_MAX) toward zero: DBL_MAX",
          sink == DBL_MAX && (excepts & FE_OVERFLOW) && errno == ERANGE);
    check("fdim(5, 3) is 2, fdim(3, 5) +0", fdim(5.0, 3.0) == 2.0 && fdim(3.0, 5.0) == 0.0 && !signbit(fdim(3.0, 5.0)));
    check("fdimf16(3, 1) is 2 exactly", FE(fdimf16(3.0f16, 1.0f16)) == 0 && sink == 2.0L);
}

/** fmaf's rounding in every rounding mode, and its errors (libc patch 0029). */
static void fmaf_checks(void)
{
    // (1 + 2^-12)^2 + 2^-53, which is 1 + 2^-11 + 2^-24 + 2^-53: just above the midpoint of two floats.
    const float x = 0x1.001p+0f, z = 0x1p-53f;
    const int   modes[] = {FE_TONEAREST, FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO};
    const float up[]    = {0x1.002002p+0f, 0x1.002002p+0f, 0x1.002p+0f, 0x1.002p+0f};
    const float down[]  = {-0x1.002002p+0f, -0x1.002p+0f, -0x1.002002p+0f, -0x1.002p+0f};
    int         rounded = 1;

    for(int i = 0; i < 4; i++)
    {
        fesetround(modes[i]);
        rounded &= fmaf(x, x, z) == up[i] && fmaf(-x, x, -z) == down[i];
    }

    fesetround(FE_TONEAREST);
    check("fmaf rounds once in every rounding mode", rounded);
    check("fmaf(1 + 2^-12, 1 + 2^-12, 0) is the even float", fmaf(x, x, 0.0f) == 0x1.002p+0f);

    int excepts = FE(fmaf(FLT_MAX, 2.0f, 0.0f));
    check("fmaf(FLT_MAX, 2, 0) overflows: ERANGE", isinf(sink) && (excepts & FE_OVERFLOW) && errno == ERANGE);
}

/** The poles of the _Float16 and bfloat16 logarithms (libc patch 0031). */
static void pole_checks(void)
{
    int excepts = FE(logf16(0.0f16));

    check("logf16(0) is a pole error: ERANGE", isinf(sink) && sink < 0 && excepts == FE_DIVBYZERO && errno == ERANGE);
    excepts = FE(log2p1f16(-1.0f16));
    check("log2p1f16(-1) is a pole error: ERANGE", isinf(sink) && excepts == FE_DIVBYZERO && errno == ERANGE);
    errno = 0;
    check("log_bf16(0) is a pole error: ERANGE", log_bf16((bfloat16){0}).bits == 0xFF80 && errno == ERANGE);
}

/** A float as a bfloat16, its upper 16 bits: exact for the numbers the checks give. */
static bfloat16 to_bfloat16(float f)
{
    uint32_t bits;

    memcpy(&bits, &f, sizeof(bits));
    return (bfloat16){(unsigned short)(bits >> 16)};
}

/** The bfloat16 functions, which <math.h> declares with their type (libc patch 0030). */
static void bfloat16_checks(void)
{
    check("sqrtbf16(4) is 2", sqrtbf16(to_bfloat16(4.0f)).bits == to_bfloat16(2.0f).bits);
    check("bf16add(1, 2) is 3", bf16add(1.0, 2.0).bits == to_bfloat16(3.0f).bits);
    check("fmaxbf16(-1, 1) is 1", fmaxbf16(to_bfloat16(-1.0f), to_bfloat16(1.0f)).bits == to_bfloat16(1.0f).bits);
    check("lroundbf16(2.5) is 3", lroundbf16(to_bfloat16(2.5f)) == 3);
    check("sizeof(bfloat16) is 2", sizeof(bfloat16) == 2);
}

/** The declarations of <math.h> (libc patch 0020). */
static void declaration_checks(void)
{
    {
        double snan = __builtin_nans(""), quiet = 0;
        check("canonicalize(sNaN) returns 0 with a quiet NaN",
              canonicalize(&quiet, &snan) == 0 && isnan(quiet) && !issignaling(quiet));
        feclearexcept(FE_ALL_EXCEPT);
        check("iscanonical(sNaN) is true, without FE_INVALID", iscanonical(snan) && !fetestexcept(FE_INVALID));
        check("issignaling", issignaling(snan) && !issignaling(1.0f) && !issignaling(1.0L));
        double       payload = 0;
        const double nan42   = __builtin_nan("0x2a");
        check("setpayloadsig returns 0", setpayloadsig(&payload, 5.0) == 0 && issignaling(payload));
        check("getpayload takes a const", getpayload(&nan42) == 42.0);
    }
}

/** C23's bits and the fixed-point numbers (libc patches 0020 and 0022). */
static void bit_checks(void)
{
    check("stdc_bit_ceil_uc overflow gives 0", stdc_bit_ceil_uc(UCHAR_MAX) == 0);
    check("stdc_bit_ceil_us overflow gives 0", stdc_bit_ceil_us(USHRT_MAX) == 0);
    check("stdc_bit_ceil_ui overflow gives 0", stdc_bit_ceil_ui(0x80000001u) == 0);
    check("stdc_bit_ceil_ul overflow gives 0", stdc_bit_ceil_ul(ULONG_MAX) == 0);
    check("stdc_bit_ceil_ull overflow gives 0", stdc_bit_ceil_ull(0x8000000000000001ull) == 0);
    check("stdc_bit_ceil_ui largest power", stdc_bit_ceil_ui(0x7fffffffu) == 0x80000000u);
    char fixed[64];
    snprintf(fixed, sizeof(fixed), "%k %r %k %hk %lk", -1.25k, FRACT_MIN, ACCUM_MIN, -3.5hk, -1.25lk);
    check("printf of negative fixed-point values",
          !strcmp(fixed, "-1.250000 -1.000000 -65536.000000 -3.500000 -1.250000"));
    check("rdivi(1, -1) is -1", rdivi(1, -1) == FRACT_MIN);
    check("rdivi(-1, -1) saturates", rdivi(-1, -1) == FRACT_MAX);
    check("lkbits takes int_lk_t", lkbits(-((int_lk_t)1 << 31)) == -1.0lk);
}

/** Text streams' positions, reads, MB_CUR_MAX and swprintf (libc patch 0024 and DOS64's swprintf). */
static void stream_checks(void)
{
    FILE       *file      = fopen("POS.TXT", "wb");
    char        first[16] = {0}, again[16] = {0};
    long        position;
    static char big[6000];

    fputs("alpha\r\nbravo\r\ncharlie\r\ndelta\r\n", file);
    fclose(file);
    file = fopen("POS.TXT", "r");
    fread(first, 1, 8, file);
    position = ftell(file);
    check("ftell in a text stream is the file offset", position == 9);
    fread(first, 1, 10, file);
    check("fseek to the position ftell gave", fseek(file, position, SEEK_SET) == 0);
    fread(again, 1, 10, file);
    check("reading again after fseek(ftell) gives the same", memcmp(first, again, 10) == 0);
    fseek(file, 0, SEEK_SET);
    fread(first, 1, 14, file);
    fseek(file, -6, SEEK_CUR);
    fread(again, 1, 6, file);
    check("fseek back from SEEK_CUR counts characters", memcmp(first + 8, again, 6) == 0);
    fclose(file);
    file = fopen("POS.TXT", "w");
    fputs("one\ntwo\n", file);
    check("ftell of a text stream being written counts CR LF", ftell(file) == 10);
    fclose(file);
    remove("POS.TXT");

    file = fopen("BIG.TXT", "wb");
    for(int i = 0; i < 400; i++) fputs("line of text\r\n", file);
    fclose(file);
    file = fopen("BIG.TXT", "r");
    check("a large fread of a text file is whole, without EOF", fread(big, 1, 3000, file) == 3000 && !feof(file));
    check("fread to the end gives the rest and EOF", fread(big, 1, 3000, file) == 2200 && feof(file));
    fclose(file);
    remove("BIG.TXT");
    check("MB_CUR_MAX is 4", MB_CUR_MAX == 4);

    wchar_t wide[32];
    check("swprintf writes a wide string",
          swprintf(wide, 32, L"%d %ls %.2f", 42, L"\u00F1", 2.5) == 9 && !wcscmp(wide, L"42 \u00F1 2.50"));
    check("swprintf gives -1 when it does not fit", swprintf(wide, 4, L"%s", "toolong") < 0 && !wcscmp(wide, L"too"));
}

/** scanf at the end of its input. */
static void scanf_checks(void)
{
    int  number = 7, other = 7, position = 7;
    char word[8] = "";

    check("sscanf of nothing is EOF", sscanf("", "%d", &number) == EOF && sscanf(" \n", "%d", &number) == EOF &&
                                          sscanf("", "%c", word) == EOF && sscanf("", "a") == EOF && number == 7);
    check("sscanf that does not match is 0", sscanf("x", "%d", &number) == 0 && sscanf("-", "%d", &number) == 0);
    check("sscanf of too few is what there was", sscanf("5", "%d%d", &number, &other) == 1 && number == 5);
    check("%* and %% are not counted",
          sscanf("1 2%3", "%*d %d%%%d", &number, &other) == 2 && number == 2 && other == 3);
    check("%[ takes characters past 127",
          sscanf("a\xC3\xB1o\nb", "%7[^\n]", word) == 1 && !strcmp(word, "a\xC3\xB1o") &&
              sscanf("\xC3\xB1o", "%7[\x80-\xFF]", word) == 1 && !strcmp(word, "\xC3\xB1"));
    check("%n at the end", sscanf("12", "%d%n", &number, &position) == 1 && position == 2);

    FILE *file = fopen("CLIBTEST.TMP", "wb+");
    int   sum = 0, count = 0;

    if(!file)
    {
        check("fscanf's file", 0);
        return;
    }

    fputs("1 2\n39", file);
    rewind(file);

    while(count < 9 && fscanf(file, "%d", &number) != EOF)
    {
        sum += number;
        count++;
    }

    check("fscanf until EOF", count == 3 && sum == 42);
    check("fscanf leaves feof set, and nothing to read", feof(file) && !ferror(file) && fgetc(file) == EOF);
    rewind(file);
    check("fscanf gives back what it did not take",
          fscanf(file, "%*d%n", &position) == 0 && position == 1 && fgetc(file) == ' ' && !feof(file));
    fclose(file);
    remove("CLIBTEST.TMP");
}

int main(int argc, char **argv)
{
    char        data[64], line[64];
    FILE       *file;
    size_t      got;
    locale_t    c_locale = newlocale(LC_ALL_MASK, "C", (locale_t)0);
    mbstate_t   state    = {0};
    wchar_t     wide;
    const char *path = getenv("PATH");
    char        command[300];

    if(argc > 1) return leave_unflushed();

    // A character written comes back as an unsigned char, whatever its sign.
    file = fopen("PUT.TMP", "wb");
    check("fputc and putc return the character written", file && fputc('A', file) == 'A' && putc(-56, file) == 200);
    if(file) fclose(file);
    remove("PUT.TMP");
    check("putchar returns the character written", putchar('\n') == '\n');

    // COMMAND.COM redirects the child's standard output to a file.
    snprintf(command, sizeof(command), "/C %s EXIT > PRINTED.TXT", argv[0]);
    check("exit writes what stdout holds",
          dos64_exec(getenv("COMSPEC"), command, NULL, 0) >= 0 &&
              bytes_of("PRINTED.TXT", data, sizeof(data)) == 7 && !memcmp(data, "printed", 7));
    check("exit writes what an open file holds",
          bytes_of("HELD.TXT", data, sizeof(data)) == 4 && !memcmp(data, "held", 4));
    remove("PRINTED.TXT");
    remove("HELD.TXT");

    check("getenv: PATH is there", path != NULL);
    check("getenv: Path is PATH", path && getenv("Path") == path);
    check("dos64_setenv, then getenv in any case",
          dos64_setenv("ClibTest", "Yes") == 0 && getenv("CLIBTEST") && !strcmp(getenv("clibtest"), "Yes"));
    check("dos64_setenv: NULL removes it", dos64_setenv("CLIBTEST", NULL) == 0 && !getenv("ClibTest"));

    check("strcoll: bytes past 127 come after ASCII", strcoll("\xC3\xB1", "z") > 0);
    check("strcoll_l: in strcoll's order", c_locale && strcoll_l("\xC3\xB1", "z", c_locale) > 0);
    check("setlocale: \"\" is \"C\"", !strcmp(setlocale(LC_ALL, ""), "C"));
    check("setlocale: others are refused", setlocale(LC_ALL, "es_ES") == NULL);

    file = fopen("CLIBTEST.TXT", "w");
    check("fopen \"w\"", file != NULL);
    fputs("one\ntwo\n", file);
    fclose(file);
    got = bytes_of("CLIBTEST.TXT", data, sizeof(data));
    check("text stream: LF is written as CR LF", got == 10 && !memcmp(data, "one\r\ntwo\r\n", 10));

    file = fopen("CLIBTEST.TXT", "r");
    check("text stream: CR LF is read as LF", file && fgets(line, sizeof(line), file) && !strcmp(line, "one\n"));
    if(file) fclose(file);

    file = fopen("CLIBTEST.TXT", "wb");
    fputs("one\n", file);
    fclose(file);
    check("binary stream: LF stays LF", bytes_of("CLIBTEST.TXT", data, sizeof(data)) == 4);

    check("fopen \"wx\" refuses a file that exists", !fopen("CLIBTEST.TXT", "wx") && errno == EEXIST);

    file = fopen("CLIBTEST.NEW", "w");
    fputs("new", file);
    fclose(file);
    check("rename replaces the file of the new name", rename("CLIBTEST.NEW", "CLIBTEST.TXT") == 0);
    got = bytes_of("CLIBTEST.TXT", data, sizeof(data));
    check("rename: the new name has the old file", got == 3 && !memcmp(data, "new", 3));
    check("remove", remove("CLIBTEST.TXT") == 0 && !fopen("CLIBTEST.TXT", "r"));
    check("remove: errno ENOENT for a file that is not there", remove("CLIBTEST.TXT") == -1 && errno == ENOENT);

    check("mbrtowc: UTF-8", mbrtowc(&wide, "\xC3\xB1", 2, &state) == 2 && wide == 0xF1);
    check("strerror: Linux's messages", !strcmp(strerror(ENOENT), "No such file or directory"));

    snprintf(data, sizeof(data), "%b %#x %p %s", 5u, 255u, (void *)0, (char *)0);
    check("printf: %b, %#x, NULL %p and %s", !strcmp(data, "101 0xff (nullptr) (null)"));

    check("dos64_fileno: stdout is handle 1", dos64_fileno(stdout) == 1);
    check("dos64_set_binary: stdout was text", dos64_set_binary(stdout, 1) == 0 && dos64_set_binary(stdout, 0) == 1);
    srand(1);
    int first[4] = {rand(), rand(), rand(), rand()};

    for(int i = 4; i < 131064; i++) rand();

    int again[4] = {rand(), rand(), rand(), rand()};
    check("rand: no repeat after 131064 numbers", memcmp(first, again, sizeof(first)) != 0);
    srand(0);
    check("srand(0): not every number 0", rand() | rand() | rand());
    srand(1);
    check("srand(1) starts as rand without srand", rand() == first[0]);

    dos64_time_zone zone = {.size = sizeof(zone)};
    time_t          now  = time(NULL);
    char            expected[16];

    dos64_time_zone_info(&zone);
    strftime(line, sizeof(line), "%Z %z", localtime(&now));
    snprintf(expected, sizeof(expected), "%s %c%02d%02d", zone.abbreviation, zone.offset < 0 ? '-' : '+',
             abs(zone.offset) / 3600, abs(zone.offset) % 3600 / 60);
    printf("Zone %s: %s\n", zone.name, line);
    check("strftime: %Z %z of localtime are the zone's", !strcmp(line, expected));
    strftime(line, sizeof(line), "%Z %z", gmtime(&now));
    check("strftime: %Z %z of gmtime are GMT +0000", !strcmp(line, "GMT +0000"));

    check("CLOCKS_PER_SEC is 1000", CLOCKS_PER_SEC == 1000);
    check("time is after 2025", time(NULL) > 1735689600);

    fenv_checks();
    math_checks();
    minmax_checks();
    overflow_checks();
    fdim_checks();
    fmaf_checks();
    bfloat16_checks();
    pole_checks();
    declaration_checks();
    bit_checks();
    stream_checks();
    scanf_checks();

    printf("CLIBTEST: %d failed\n", failures);
    return failures != 0;
}