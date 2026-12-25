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
 * @file chrioctl.h
 * @brief What CHRIOCTL.SYS's IOCTL$ device gives and takes on its control channel, for CHRTEST.EXE.
 */

#ifndef CHRIOCTL_H
#define CHRIOCTL_H

#include <stdint.h>

#define CHRIOCTL_SMALL_REFUSED 0x01  ///< dos64k_add_char_device_size() refused a size below ABI 19's structure.
#define CHRIOCTL_OLD_ADDED     0x02  ///< OLDABI$ was added by dos64k_add_char_device().
#define CHRIOCTL_ABI_20        0x04  ///< The kernel said ABI 20 or later.

/** IOCTL$'s control channel: DOS64_IOCTL_READ_CONTROL gives it all, DOS64_IOCTL_WRITE_CONTROL sets value and refuse. */
typedef struct
{
    uint32_t opens;    ///< Opens the device let.
    uint32_t closes;   ///< Closes it was told of.
    uint32_t value;    ///< What the last write set.
    uint32_t refuse;   ///< Nonzero: opens are refused with DOS64_E_ACCESS_DENIED.
    uint32_t loaded;   ///< CHRIOCTL_* of what DriverEntry saw.
    uint32_t refused;  ///< Opens refused.
} chrioctl_state;

#endif  // CHRIOCTL_H