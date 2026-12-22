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
 * @file pen.c
 * @brief The pen syscalls, group 0x06's 0x50 to 0x5F: graphics tablets' pens' pressure, tilt and buttons (D350).
 */

#include "dev/pen.h"
#include "core/syscall.h"
#include "proc/syscalls.h"

#define READ_AT_ONCE 16  ///< Reports DOS64_SYS_PEN_READ copies to the program at a time.

static int64_t sys_state(syscall_frame *frame)
{
    dos64_pen pen;
    int       tablets = pen_state(&pen);
    int64_t   status  = user_write((void *)SYSCALL_ARG0(frame), &pen, sizeof(pen));

    return status < 0 ? status : tablets;
}

static int64_t sys_read(syscall_frame *frame)
{
    dos64_pen *to    = (dos64_pen *)SYSCALL_ARG0(frame);
    uint64_t   count = SYSCALL_ARG1(frame);
    int64_t    given = 0;

    // A buffer the program cannot take loses no report.
    if(count > DOS64_PEN_QUEUE) count = DOS64_PEN_QUEUE;
    if(count && !user_access(to, count * sizeof(dos64_pen), true)) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    while((uint64_t)given < count)
    {
        dos64_pen pens[READ_AT_ONCE];
        unsigned  want  = count - (uint64_t)given < READ_AT_ONCE ? (unsigned)(count - (uint64_t)given) : READ_AT_ONCE;
        unsigned  taken = pen_take(pens, want);

        if(!taken) break;

        int64_t status = user_write(to + given, pens, taken * sizeof(dos64_pen));

        if(status < 0) return status;

        given += taken;
    }

    return given;
}

void pen_syscalls_init(void)
{
    syscall_register(DOS64_SYS_PEN_STATE, sys_state);
    syscall_register(DOS64_SYS_PEN_READ, sys_read);
}