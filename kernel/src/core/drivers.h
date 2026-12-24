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
 * @file drivers.h
 * @brief Loadable drivers: the functions DOS64.SYS exports to them, and loading them.
 *
 * DEVICE= in CONFIG.SYS and DOS64_SYS_LOAD_DRIVER load drivers; <dos64/driver.h> is their side of it. IFS= and
 * DOS64_SYS_LOAD_DRIVER load file system drivers, .IFS files, told by their FS_NAME export (D392): an FSD is laid out
 * as a driver, and the kernel calls its FS_INIT for each instance a line makes, never its entry point.
 */

#ifndef DOS64_KERNEL_CORE_DRIVERS_H
#define DOS64_KERNEL_CORE_DRIVERS_H

#include <stdint.h>

/** A driver that stayed loaded, as MEM lists it. */
typedef struct loaded_driver
{
    struct loaded_driver *next;      ///< In the order they were loaded.
    char                  name[64];  ///< The file name, without its directory.
    char                  path[260];
    char                  arguments[128];
    uint64_t              base;
    uint64_t              pages;
} loaded_driver;

/** What a line loads: DEVICE='s drivers, IFS='s file system drivers, or either, as DEVLOAD does. */
typedef enum
{
    DRIVER_ANY,
    DRIVER_DEVICE,
    DRIVER_FSD
} driver_kind;

/**
 * Loads the driver at @p path, with what followed it on its line, and runs its entry point; or a file system driver,
 * whose FS_INIT is called, the image loaded once for every line naming the same file, each further one an instance of
 * its own, and a line the same as an earlier one doing nothing. 0 when it stays loaded, otherwise a negated DOS64_E_*
 * code, which a driver of another kind than @p kind is refused with: DOS64_E_BAD_FORMAT.
 */
int64_t driver_load(const char *path, const char *arguments, driver_kind kind);

/** Driver @p index of those loaded, in the order they were loaded; NULL past the last. */
const loaded_driver *driver_at(unsigned index);

/**
 * The loaded driver whose image holds @p address, or that added the character or block device structure at @p address;
 * NULL for none.
 */
const loaded_driver *driver_owning(const void *address);

/** Registers DOS64_SYS_LOAD_DRIVER. */
void drivers_init(void);

#endif  // DOS64_KERNEL_CORE_DRIVERS_H