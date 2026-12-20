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
 * @file security.h
 * @brief DR-DOS's system security (D241, D242): secured partitions, their keys, and the security directory.
 *
 * Secured partitions get drive letters as other FAT partitions do, but are only used when their disk is open: the disk
 * DOS64 started from is, as DR-DOS's own disk is to DR-DOS, and any other once its Master Key is given. Security is on
 * when DOS64 started from a disk with a Master Key: LOGIN then takes the User Key, whose hash USER.SYS keeps in the
 * security directory, or the Master Key.
 */

#ifndef DOS64_KERNEL_FS_SECURITY_H
#define DOS64_KERNEL_FS_SECURITY_H

#include <stdbool.h>
#include <stddef.h>

#include "block/block.h"

#define SECURITY_NONE   0  ///< No key matched.
#define SECURITY_USER   1  ///< The User Key.
#define SECURITY_MASTER 2  ///< A Master Key: the start-up disk's, or one that opened other disks.

/** Opens the disk DOS64 started from, @p boot a volume on it, or none. */
void security_init(block_device *boot);

/** Whether @p partition is a secured one on a disk that is not open. */
bool security_closed(const block_device *partition);

/** Whether security is on: DOS64 started from a disk with a Master Key. */
bool security_on(void);

/** How many secured partitions are closed now. */
int security_closed_count(void);

/** Checks a key: SECURITY_USER, SECURITY_MASTER, opening the disks it is the Master Key of, or SECURITY_NONE. */
int security_check(const char *key);

/** The security directory, "C:\\DOS64" until LOGIN sets another. */
const char *security_directory(void);

/** Sets the security directory, which must exist. */
bool security_set_directory(const char *path);

/**
 * Turns security on or changes its keys, @p master being the Master Key it has (or anything while it is off): with
 * @p new_master and @p new_user, the start-up disk's FAT partitions are secured, its MBR gets the Master Key and
 * USER.SYS the User Key; without @p new_master it is turned off. FS_BAD_PASSWORD for a wrong Master Key,
 * FS_NAME_INVALID for keys that are not, FS_UNSUPPORTED when DOS64 did not start from a
 * partitioned disk.
 */
int security_set(const char *master, const char *new_master, const char *new_user);

#endif  // DOS64_KERNEL_FS_SECURITY_H