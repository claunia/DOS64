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
 * @file ioctl.c
 * @brief The IOCTL syscall: device information, raw mode and input and output status of handles.
 */

#include <base/string.h>

#include "console/con.h"
#include "core/syscall.h"
#include "proc/handles.h"
#include "proc/process.h"
#include "proc/syscalls.h"

static bool is_con(const open_file *f) { return f->device && !base_strcmp(f->device->name, "CON"); }

static int64_t sys_ioctl(syscall_frame *frame)
{
    open_file *f = handle_get(process_current(), (int64_t)SYSCALL_ARG0(frame));

    if(!f) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    switch(SYSCALL_ARG1(frame))
    {
        case DOS64_IOCTL_GET_INFO:
            if(!f->device) return f->drive;

            return f->device->info | (is_con(f) && con_is_raw() ? DOS64_DEVICE_RAW : 0);

        case DOS64_IOCTL_SET_INFO:
            if(!f->device) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

            if(is_con(f)) con_set_raw(SYSCALL_ARG2(frame) & DOS64_DEVICE_RAW);

            return 0;

        case DOS64_IOCTL_INPUT:
            if(f->device) return f->device->input_ready(f->device) ? 1 : 0;

            return f->position < f->size ? 1 : 0;

        case DOS64_IOCTL_OUTPUT:
            return 1;

        default:
            return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);
    }
}

void ioctl_syscalls_init(void) { syscall_register(DOS64_SYS_IOCTL, sys_ioctl); }