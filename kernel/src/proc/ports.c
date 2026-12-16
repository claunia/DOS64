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
 * @file ports.c
 * @brief The port syscalls: the settings of the serial and parallel ports, as MODE COMn and MODE LPTn see them.
 */

#include "core/syscall.h"
#include "dev/chardev.h"
#include "proc/syscalls.h"

static int64_t sys_port_get(syscall_frame *frame)
{
    dos64_port_settings settings;
    int64_t             status = chardev_port_get((unsigned)SYSCALL_ARG0(frame), &settings);

    return status < 0 ? status : user_write((void *)SYSCALL_ARG1(frame), &settings, sizeof(settings));
}

static int64_t sys_port_set(syscall_frame *frame)
{
    dos64_port_settings settings;
    int64_t             status = user_read(&settings, (const void *)SYSCALL_ARG1(frame), sizeof(settings));

    return status < 0 ? status : chardev_port_set((unsigned)SYSCALL_ARG0(frame), &settings);
}

void ports_syscalls_init(void)
{
    syscall_register(DOS64_SYS_PORT_GET, sys_port_get);
    syscall_register(DOS64_SYS_PORT_SET, sys_port_set);
}