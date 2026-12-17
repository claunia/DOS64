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

#include "core/syscall.h"
#include "dev/rtc.h"
#include "dev/timer.h"
#include "proc/syscalls.h"

static int64_t sys_get_time(syscall_frame *frame)
{
    rtc_time now;

    if(!rtc_get(&now)) return SYSCALL_ERROR(DOS64_E_GENERAL_FAILURE);

    // The clock gives whole seconds; the hundredths come from the tick count.
    dos64_time out = {
        now.year, now.month, now.day, now.hour, now.minute, now.second, (uint8_t)(timer_ticks() % 1000 / 10)};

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

    return rtc_set(&now) ? 0 : SYSCALL_ERROR(DOS64_E_GENERAL_FAILURE);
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
}