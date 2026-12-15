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
 * @file chardev.h
 * @brief Character devices: CON, AUX, PRN, NUL and the others, whose names work in any directory.
 */

#ifndef DOS64_KERNEL_DEV_CHARDEV_H
#define DOS64_KERNEL_DEV_CHARDEV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct
{
    const char *name;  ///< Upper case, without a colon.
    uint16_t    info;  ///< DOS64_DEVICE_* bits for IOCTL.

    /** Reads up to @p length bytes; returns the bytes read, 0 at the end, or a negated DOS64_E_* code. */
    int64_t (*read)(void *buffer, size_t length);

    /** Writes bytes; returns the bytes written or a negated DOS64_E_* code. */
    int64_t (*write)(const void *buffer, size_t length);

    bool (*input_ready)(void);
} char_device;

/** Finds a device by name, without regard to case; "CON" and "CON:" are the same. NULL when there is none. */
const char_device *chardev_find(const char *name);

#endif  // DOS64_KERNEL_DEV_CHARDEV_H