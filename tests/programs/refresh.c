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
 * @file refresh.c
 * @brief Times WAIT_RETRACE against the rate DOS64_SYS_VIDEO_REFRESH gives, in text mode, 13h, 12h and the native
 * mode; what it measured and the failure mask go to AUX.
 *
 * In each mode it asks the rate, then waits for the retrace for five seconds, changing a pixel or a cell after each,
 * and counts the frames: within 1% of the rate passes. A line for each mode gives the rate, how it is known, the
 * frames, the time and the shortest and longest frame, in microseconds.
 */

#include "dos64.h"

#define SECONDS 5

/** DOS64_SYS_VIDEO_REFRESH: the rate in millihertz, and how it is known, from RDX. */
static int64_t refresh(uint64_t *source)
{
    int64_t  result;
    uint64_t rdx = 0;

    __asm__ volatile("syscall"
                     : "=a"(result), "+d"(rdx)
                     : "a"((uint64_t)DOS64_SYS_VIDEO_REFRESH)
                     : "rcx", "r11", "rdi", "rsi", "r8", "r9", "r10", "memory");

    *source = rdx;

    return result;
}

static void put_number(uint64_t n)
{
    char text[21];
    int  at = 20;

    text[at] = '\0';

    do
    {
        text[--at] = (char)('0' + n % 10);
        n /= 10;
    } while(n);

    test_write(DOS64_STDAUX, &text[at]);
}

/** Times the retrace in @p mode, named @p name; false when the frames are not at the rate. */
static int measure(uint64_t mode, const char *name)
{
    dos64_video_map map;
    uint64_t        source;

    if(DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, mode, 0) < 0 || DOS64_CALL1(DOS64_SYS_VIDEO_MAP, &map) < 0) return 0;

    int64_t rate = refresh(&source);

    if(rate <= 0) return 0;

    // From the start of a frame, every frame for five seconds.
    DOS64_CALL0(DOS64_SYS_VIDEO_WAIT_RETRACE);

    uint64_t start = (uint64_t)DOS64_CALL0(DOS64_SYS_MICROSECONDS), last = start, now = start;
    uint64_t frames = 0, shortest = ~0ULL, longest = 0;
    uint8_t *pixels = map.address;

    while(now - start < SECONDS * 1000000ULL)
    {
        DOS64_CALL0(DOS64_SYS_VIDEO_WAIT_RETRACE);
        now = (uint64_t)DOS64_CALL0(DOS64_SYS_MICROSECONDS);
        frames++;

        if(now - last < shortest) shortest = now - last;
        if(now - last > longest) longest = now - last;

        last = now;

        // Something new to show in each frame: a pixel's byte, or a cell's character.
        pixels[frames % 64] = (uint8_t)frames;
    }

    // Frames a second, in millihertz, against the rate.
    uint64_t measured = frames * 1000000000ULL / (now - start);
    uint64_t off      = measured > (uint64_t)rate ? measured - (uint64_t)rate : (uint64_t)rate - measured;

    DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_TEXT_80X25, 0);

    test_write(DOS64_STDAUX, "REFRESH ");
    test_write(DOS64_STDAUX, name);
    test_write(DOS64_STDAUX, ": rate ");
    put_number((uint64_t)rate);
    test_write(DOS64_STDAUX, source == DOS64_REFRESH_MEASURED  ? " mHz measured, "
                             : source == DOS64_REFRESH_DERIVED ? " mHz derived, "
                                                               : " mHz assumed, ");
    put_number(frames);
    test_write(DOS64_STDAUX, " frames in ");
    put_number(now - start);
    test_write(DOS64_STDAUX, " us = ");
    put_number(measured);
    test_write(DOS64_STDAUX, " mHz, frames ");
    put_number(shortest);
    test_write(DOS64_STDAUX, " to ");
    put_number(longest);
    test_write(DOS64_STDAUX, " us\r\n");

    return off * 100 <= (uint64_t)rate;
}

int main(dos64_pib *pib)
{
    (void)pib;
    int failed = 0;

    if(!measure(DOS64_VIDEO_TEXT_80X25, "text")) failed |= 1 << 0;
    if(!measure(DOS64_VIDEO_VGA_320X200, "13h")) failed |= 1 << 1;
    if(!measure(DOS64_VIDEO_VGA_640X480, "12h")) failed |= 1 << 2;
    if(!measure(DOS64_VIDEO_NATIVE, "native")) failed |= 1 << 3;

    return test_report("REFRESH", failed);
}