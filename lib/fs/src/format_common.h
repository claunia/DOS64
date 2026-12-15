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
 * @file format_common.h
 * @brief What formatting FAT and exFAT volumes shares.
 */

#ifndef DOS64_FS_FORMAT_COMMON_H
#define DOS64_FS_FORMAT_COMMON_H

#include <fs/fs.h>

/**
 * Writes the boot program of formatted volumes at @p code, @p offset bytes into the boot sector: on a BIOS computer
 * it says that the disk does not start there and waits for a key to restart. Returns the bytes written.
 */
size_t fs_boot_program(uint8_t *code, uint32_t offset);

/** The serial number DOS makes from the date and time of formatting. */
uint32_t fs_serial_from_time(const fs_device *device);

#endif  // DOS64_FS_FORMAT_COMMON_H