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
 * @file clock.c
 * @brief The system's clock: UTC, kept from the RTC and the timer, and local time through the time zone (D255).
 */

#include <base/string.h>

#include "core/clock.h"
#include "core/log.h"
#include "core/work.h"
#include "dev/timer.h"

static tz_zone           zone;
static bool              rtc_utc;
static int64_t           base_us;     ///< UTC when timer_microseconds() was 0.
static int32_t           rtc_offset;  ///< The offset the RTC's local time was last written with.
static volatile bool     check_queued;
static volatile uint64_t last_check;

static int64_t floor_div(int64_t a, int64_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

static int64_t seconds_of(const rtc_time *t)
{ return tz_days(t->year, t->month, t->day) * 86400 + t->hour * 3600 + t->minute * 60 + t->second; }

static rtc_time time_of(int64_t seconds)
{
    int      year, month, day;
    int64_t  days   = floor_div(seconds, 86400);
    int64_t  within = seconds - days * 86400;
    rtc_time t;

    tz_date(days, &year, &month, &day);
    t.year   = (uint16_t)year;
    t.month  = (uint8_t)month;
    t.day    = (uint8_t)day;
    t.hour   = (uint8_t)(within / 3600);
    t.minute = (uint8_t)(within / 60 % 60);
    t.second = (uint8_t)(within % 60);
    return t;
}

/** Starts the clock again from the RTC, read as UTC or as the zone's local time. */
static void from_rtc(void)
{
    rtc_time now;

    if(!rtc_get(&now)) return;

    int64_t seconds = seconds_of(&now);
    int64_t utc     = rtc_utc ? seconds : tz_utc_of(&zone, seconds);

    rtc_offset = rtc_utc ? 0 : (int32_t)(seconds - utc);
    base_us    = utc * 1000000 - (int64_t)timer_microseconds();
}

/** Writes UTC @p seconds to the RTC, as UTC or as local time. */
static bool to_rtc(int64_t seconds)
{
    int32_t  offset = rtc_utc ? 0 : tz_at(&zone, seconds).offset;
    rtc_time t      = time_of(seconds + offset);

    if(!rtc_set(&t)) return false;

    rtc_offset = offset;
    return true;
}

/** An RTC that holds local time is moved when summer time starts or ends. */
static void check_work(void *argument)
{
    (void)argument;

    check_queued = false;

    int64_t utc = floor_div(clock_utc(), 1000000);

    if(rtc_utc || tz_at(&zone, utc).offset == rtc_offset) return;

    int32_t old = rtc_offset;

    if(to_rtc(utc))
        klog("clock", "%s: the RTC moves from UTC%+d to UTC%+d min", tz_at(&zone, utc).abbreviation, old / 60,
             rtc_offset / 60);
}

static void on_tick(uint64_t ticks)
{
    // Every second is enough: the change is looked for, not timed.
    if(check_queued || ticks - last_check < 1000) return;

    last_check   = ticks;
    check_queued = work_defer(check_work, NULL);
}

void clock_init(void)
{
    tz_utc(&zone);
    from_rtc();
    timer_on_tick(on_tick);
}

void clock_set_zone(const tz_zone *z)
{
    zone = *z;
    from_rtc();
    klog("clock", "time zone %s, %s, UTC%+d min; the RTC holds %s", zone.name,
         tz_at(&zone, floor_div(clock_utc(), 1000000)).abbreviation,
         tz_at(&zone, floor_div(clock_utc(), 1000000)).offset / 60, rtc_utc ? "UTC" : "local time");
}

const tz_zone *clock_zone(void) { return &zone; }

void clock_set_rtc_utc(bool utc)
{
    rtc_utc = utc;
    from_rtc();

    // TZ= said what the RTC held before this line.
    klog("clock", "the RTC holds %s", utc ? "UTC" : "local time");
}

bool clock_rtc_utc(void) { return rtc_utc; }

int64_t clock_utc(void) { return base_us + (int64_t)timer_microseconds(); }

bool clock_set_utc(int64_t microseconds)
{
    if(!to_rtc(floor_div(microseconds, 1000000))) return false;

    base_us = microseconds - (int64_t)timer_microseconds();
    return true;
}

void clock_local(rtc_time *time, uint8_t *hundredths)
{
    int64_t us      = clock_utc();
    int64_t seconds = floor_div(us, 1000000);

    *time = time_of(tz_local(&zone, seconds));

    if(hundredths) *hundredths = (uint8_t)((us - seconds * 1000000) / 10000);
}

bool clock_set_local(const rtc_time *time) { return clock_set_utc(tz_utc_of(&zone, seconds_of(time)) * 1000000); }

int64_t clock_utc_of_local(const rtc_time *time) { return tz_utc_of(&zone, seconds_of(time)); }

rtc_time clock_local_of(int64_t seconds) { return time_of(tz_local(&zone, seconds)); }

rtc_time clock_rtc_of(int64_t seconds) { return time_of(rtc_utc ? seconds : tz_local(&zone, seconds)); }