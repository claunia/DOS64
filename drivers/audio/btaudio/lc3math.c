// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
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
 * @file lc3math.c
 * @brief The few functions of <math.h> that liblc3 calls, for BTAUDIO.SYS, which has no C library (D386).
 *
 * Compiled with liblc3, with SSE: each is the instruction or a few of them. liblc3 calls them between
 * dos64k_fpu_begin() and dos64k_fpu_end(), as all of its code runs. The host's tests use the C library's instead.
 */

#include <stdint.h>

float fabsf(float x)
{
    union
    {
        float    f;
        uint32_t u;
    } v = {x};

    v.u &= 0x7FFFFFFFu;
    return v.f;
}

float sqrtf(float x)
{
    __asm__("sqrtss %1, %0" : "=x"(x) : "x"(x));
    return x;
}

float fmaxf(float x, float y)
{
    if(x != x) return y;

    if(y != y) return x;

    return x > y ? x : y;
}

float fminf(float x, float y)
{
    if(x != x) return y;

    if(y != y) return x;

    return x < y ? x : y;
}

float truncf(float x)
{
    // Every float of 2^23 or more, and every NaN or infinity, is whole already.
    if(!(fabsf(x) < 8388608.0f)) return x;

    union
    {
        float    f;
        uint32_t u;
    } t = {(float)(int32_t)x}, sign = {x};

    // Between -1 and 1, the zero of the sign of x.
    if(t.f == 0) t.u = sign.u & 0x80000000u;

    return t.f;
}

float floorf(float x)
{
    float t = truncf(x);

    return t > x ? t - 1.0f : t;
}