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
 * @brief The display's refresh rate, and its frames: what WAIT_RETRACE waits for and the screen is redrawn at.
 *
 * Frames are counted on the timer's clock from the start of one, every 10^12 / rate nanoseconds. A frame starts at
 * the first tick at or after its time, so WAIT_RETRACE wakes at the tick the screen is redrawn at.
 *
 * The VGA's input status register, port 3DAh, has the vertical retrace in bit 3. On hardware whose VGA part still
 * makes the picture it is the display's own retrace; in a mode the firmware's GOP set it may be a VGA timing the
 * display does not follow, or nothing: QEMU's VGA turns it over at every read, and ports nothing decodes read FFh. So
 * it is believed only when it rises at the rate the EDID gives, within 1%. Then WAIT_RETRACE watches it for the
 * retrace, the frames starting again from each one seen, and the frames are counted at the rate it gave.
 */

#include "dev/refresh.h"
#include "arch/cpu.h"
#include "core/kernel.h"
#include "core/log.h"
#include "core/work.h"
#include "dev/display_timing.h"
#include "dev/framebuffer.h"
#include "dev/hpet.h"
#include "dev/timer.h"

#include <dos64/syscalls.h>

#define ASSUMED_RATE 60000  ///< Millihertz, when nothing tells.

#define VGA_STATUS  0x3DA  ///< The VGA's input status register 1, in its colour addresses.
#define VGA_RETRACE 0x08   ///< Its vertical retrace bit.

#define PROBE_EDGES    5  ///< Retraces timed to believe the status register.
#define RETRACE_MISSES 3  ///< Waits in a row without the retrace before the status register is no longer watched.

static uint32_t millihertz = ASSUMED_RATE;
static uint32_t source     = DOS64_REFRESH_ASSUMED;
static uint64_t period_ns  = 1000000000000ULL / ASSUMED_RATE;  ///< A frame's length.
static uint64_t origin_ns;  ///< When a frame started, on timer_microseconds()'s clock.
static bool     retrace;    ///< The status register shows the display's retrace.
static uint32_t misses;     ///< Waits in a row that did not see it.

static void set_rate(uint32_t rate, uint32_t how)
{
    millihertz = rate;
    source     = how;
    period_ns  = 1000000000000ULL / rate;
}

/** The number of the frame under way at @p ns. */
static uint64_t frame_at(uint64_t ns) { return ns < origin_ns ? 0 : (ns - origin_ns) / period_ns; }

static bool status_retrace(void) { return inb(VGA_STATUS) & VGA_RETRACE; }

/** The rate of the status register's retraces when it rises at about @p expected millihertz; 0 when it does not. */
static uint32_t probe(uint32_t expected)
{
    uint64_t period = 1000000000ULL / expected, times[PROBE_EDGES];
    uint64_t start = timer_microseconds(), shortest = 1000000000ULL / DISPLAY_TIMING_HIGHEST;
    size_t   count = 0;
    bool     was   = status_retrace();

    // Up to five and a half frames, or one and a half without a retrace at all.
    while(count < PROBE_EDGES)
    {
        uint64_t now = timer_microseconds();
        bool     is  = status_retrace();

        if(now - start > period * 11 / 2 || (!count && now - start > period * 3 / 2)) break;

        if(is && !was)
        {
            // A bit that turns over faster than any display is no retrace, QEMU's at each read.
            if(count && now - times[count - 1] < shortest) return 0;

            times[count++] = now;
        }

        was = is;
    }

    uint32_t rate = display_timing_from_retraces(times, count);
    uint32_t off  = rate > expected ? rate - expected : expected - rate;

    if(!rate || off * 100 > expected)
    {
        if(rate) klog("video", "the VGA's retrace comes at %u mHz, not the display's", rate);

        return 0;
    }

    origin_ns = times[count - 1] * 1000;

    return rate;
}

void refresh_init(void)
{
    uint32_t rate = 0;

    if(framebuffer_available())
        rate =
            display_timing_from_edid(boot_info->edid, boot_info->edid_size, framebuffer_width(), framebuffer_height());

    if(rate < DISPLAY_TIMING_LOWEST || rate > DISPLAY_TIMING_HIGHEST)
    {
        klog("video", "refresh rate %u.%03u Hz, assumed", ASSUMED_RATE / 1000, ASSUMED_RATE % 1000);
        return;
    }

    set_rate(rate, DOS64_REFRESH_DERIVED);

    // The clock has to be finer than the timer's millisecond to time retraces.
    uint32_t measured = hpet_available() ? probe(rate) : 0;

    if(measured)
    {
        set_rate(measured, DOS64_REFRESH_MEASURED);
        retrace = true;
    }

    klog("video", "refresh rate %u.%03u Hz, %s", millihertz / 1000, millihertz % 1000,
         retrace ? "from the VGA's retrace" : "from the EDID");
}

uint32_t refresh_millihertz(void) { return millihertz; }

uint32_t refresh_source(void) { return source; }

bool refresh_frame_starts(uint64_t ticks)
{ return ticks && frame_at(ticks * 1000000) != frame_at((ticks - 1) * 1000000); }

/** Waits for the status register's retrace due at @p due_ns; false when it does not come by half a frame after. */
static bool wait_status(uint64_t due_ns)
{
    // Asleep until 2 ms before it is due, then watching for it.
    uint64_t wake = due_ns / 1000000, until = (due_ns + period_ns / 2) / 1000;

    wake = wake > 2 ? wake - 2 : 0;

    while(timer_ticks() < wake) kernel_wait();

    for(bool was = status_retrace();;)
    {
        uint64_t now = timer_microseconds();
        bool     is  = status_retrace();

        if(is && !was)
        {
            origin_ns = now * 1000;
            misses    = 0;
            return true;
        }

        if(now > until) return false;

        was = is;
    }
}

void refresh_wait(void)
{
    uint64_t next = origin_ns + (frame_at(timer_microseconds() * 1000) + 1) * period_ns;

    if(retrace)
    {
        if(wait_status(next)) return;

        if(++misses >= RETRACE_MISSES)
        {
            retrace = false;
            klog("video", "the VGA's retrace stopped: frames are timed by the clock");
        }

        next = origin_ns + (frame_at(timer_microseconds() * 1000) + 1) * period_ns;
    }

    // The first tick at or after the frame's start.
    uint64_t tick = (next + 999999) / 1000000;

    while(timer_ticks() < tick) kernel_wait();
}