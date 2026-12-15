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
 * @file ramdisk.h
 * @brief RAM disks: block devices in memory, like RAMDRIVE.SYS.
 */

#ifndef DOS64_DRIVERS_STORAGE_RAMDISK_H
#define DOS64_DRIVERS_STORAGE_RAMDISK_H

#include <stdint.h>

#include "block/block.h"

/**
 * Creates and registers a zeroed RAM disk of @p bytes (rounded up to whole 512-byte sectors), named ram0, ram1 and
 * so on. Returns NULL when there is not enough contiguous memory.
 */
block_device *ramdisk_create(uint64_t bytes);

#endif  // DOS64_DRIVERS_STORAGE_RAMDISK_H