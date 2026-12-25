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

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fs/ifs.h"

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

/**
 * Loads the boot volume's full file system driver at the hand-over (D392), from its file's @p size bytes at @p file,
 * read through the mini driver: its first instance's FS_INIT is given @p arguments and @p mini, what MFS_INIT left. The
 * FSD registered, or NULL when it did not load, and why in @p why, as driver_load() returns it.
 */
ifs_fsd *driver_load_boot_fsd(const char *path, const char *arguments, const void *file, size_t size, void *mini,
                              int64_t *why);

/** A mini file system driver laid out (D392): its FSD, its MFS_* entry points, and its memory. */
typedef struct
{
    ifs_fsd fsd;
    int (*init)(void *pBootData, char *pBoot, void **pMiniFSD);
    int (*term)(void);
    uint64_t base;
    uint64_t physical;
    uint64_t pages;
} driver_mini;

/**
 * Lays out the mini driver whose file is the @p size bytes at @p file, which may import only the FSH_* helpers,
 * dos64k_alloc(), dos64k_free(), dos64k_log() and the memory functions. Neither MFS_INIT nor FS_INIT is called.
 */
bool driver_load_mini(const void *file, size_t size, driver_mini *mini);

/** Frees a mini driver's memory, once its volume is released and MFS_TERM called. */
void driver_unload_mini(driver_mini *mini);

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