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
 * @file time.c
 * @brief The time syscalls: local date and time, milliseconds since start-up, and sleeping.
 */

#include <base/string.h>

#include "core/clock.h"
#include "core/syscall.h"
#include "dev/rtc.h"
#include "dev/timer.h"
#include "proc/syscalls.h"

static int64_t sys_get_time(syscall_frame *frame)
{
    rtc_time now;
    uint8_t  hundredths;

    // Local time, in the zone of TZ= (D255).
    clock_local(&now, &hundredths);

    dos64_time out = {now.year, now.month, now.day, now.hour, now.minute, now.second, hundredths};

    return user_write((void *)SYSCALL_ARG0(frame), &out, sizeof(out));
}

static int64_t sys_set_time(syscall_frame *frame)
{
    dos64_time in;
    int64_t    status = user_read(&in, (const void *)SYSCALL_ARG0(frame), sizeof(in));

    if(status < 0) return status;

    if(in.year < 1980 || in.year > 2099 || !in.month || in.month > 12 || !in.day || in.day > 31 || in.hour > 23 ||
       in.minute > 59 || in.second > 59)
        return SYSCALL_ERROR(DOS64_E_INVALID_DATA);

    rtc_time now = {in.year, in.month, in.day, in.hour, in.minute, in.second};

    return clock_set_local(&now) ? 0 : SYSCALL_ERROR(DOS64_E_GENERAL_FAILURE);
}

static int64_t sys_get_utc(syscall_frame *frame)
{
    (void)frame;

    return clock_utc();
}

static int64_t sys_set_utc(syscall_frame *frame)
{
    int64_t us = (int64_t)SYSCALL_ARG0(frame);

    // DOS's years, 1980 to 2099, as DOS64_SYS_SET_TIME takes them.
    if(us < 315532800ll * 1000000 || us >= 4102444800ll * 1000000) return SYSCALL_ERROR(DOS64_E_INVALID_DATA);

    return clock_set_utc(us) ? 0 : SYSCALL_ERROR(DOS64_E_GENERAL_FAILURE);
}

/** Writes @p bytes of @p from to a structure whose first field is its size, as large as the program's is. */
static int64_t write_sized(void *to, const void *from, size_t bytes)
{
    uint32_t size;
    int64_t  r = user_read(&size, to, sizeof(size));

    if(r < 0) return r;

    if(size < sizeof(size)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    return user_write(to, from, size < bytes ? size : bytes);
}

static int64_t sys_time_zone(syscall_frame *frame)
{
    const tz_zone  *zone = clock_zone();
    int64_t         utc  = clock_utc();
    tz_type         now  = tz_at(zone, utc >= 0 ? utc / 1000000 : (utc - 999999) / 1000000);
    dos64_time_zone out  = {.size = sizeof(out), .offset = now.offset, .summer = now.dst, .rtc_utc = clock_rtc_utc()};

    base_strlcpy(out.name, zone->name, sizeof(out.name));
    base_strlcpy(out.abbreviation, now.abbreviation, sizeof(out.abbreviation));

    return write_sized((void *)SYSCALL_ARG0(frame), &out, sizeof(out));
}

static int64_t sys_convert_time(syscall_frame *frame)
{
    void           *at   = (void *)SYSCALL_ARG0(frame);
    uint64_t        how  = SYSCALL_ARG1(frame);
    const tz_zone  *zone = clock_zone();
    dos64_zone_time time;
    int64_t         r = user_read(&time, at, sizeof(time));

    if(r < 0) return r;

    if(how & ~(uint64_t)(DOS64_CONVERT_FROM_LOCAL | DOS64_CONVERT_SECOND))
        return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(how & DOS64_CONVERT_FROM_LOCAL)
        time.utc = how & DOS64_CONVERT_SECOND ? tz_utc_of_second(zone, time.local) : tz_utc_of(zone, time.local);

    tz_type type = tz_at(zone, time.utc);

    time.local  = time.utc + type.offset;
    time.offset = type.offset;
    time.summer = type.dst;
    base_memset(time.reserved, 0, sizeof(time.reserved));

    return user_write(at, &time, sizeof(time));
}

static int64_t sys_ticks(syscall_frame *frame)
{
    (void)frame;

    return (int64_t)timer_ticks();
}

static int64_t sys_microseconds(syscall_frame *frame)
{
    (void)frame;

    return (int64_t)timer_microseconds();
}

static int64_t sys_sleep(syscall_frame *frame)
{
    timer_sleep(SYSCALL_ARG0(frame));

    return 0;
}

void time_syscalls_init(void)
{
    syscall_register(DOS64_SYS_GET_TIME, sys_get_time);
    syscall_register(DOS64_SYS_SET_TIME, sys_set_time);
    syscall_register(DOS64_SYS_TICKS, sys_ticks);
    syscall_register(DOS64_SYS_SLEEP, sys_sleep);
    syscall_register(DOS64_SYS_MICROSECONDS, sys_microseconds);
    syscall_register(DOS64_SYS_GET_UTC, sys_get_utc);
    syscall_register(DOS64_SYS_SET_UTC, sys_set_utc);
    syscall_register(DOS64_SYS_TIME_ZONE, sys_time_zone);
    syscall_register(DOS64_SYS_CONVERT_TIME, sys_convert_time);
}