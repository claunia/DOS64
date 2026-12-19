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
 * @file scan.h
 * @brief UNFORMAT without an image: rebuilds a FAT or exFAT volume from the directories left in its data area.
 */

#ifndef DOS64_UNFORMAT_SCAN_H
#define DOS64_UNFORMAT_SCAN_H

#include <stdbool.h>
#include <stdint.h>

#include <fs/fs.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum
    {
        SCAN_OK,
        SCAN_NOT_FAT,  ///< The volume has no FAT, or exFAT, filesystem now to rebuild into.
        SCAN_IO,       ///< A sector could not be read or written.
        SCAN_MEMORY,
        SCAN_NONE,  ///< No directory was found.
    } scan_status;

    typedef struct
    {
        uint32_t directories;  ///< Found, the top ones put in the root directory.
        uint32_t files;
        uint32_t truncated;  ///< Files cut where another file or directory, or the volume's end, was.
    } scan_result;

    /** Told of each directory and file found, by its path from the root, such as "\SUBDIR.1\NAME.TXT". */
    typedef void (*scan_each)(void *context, const char *path, bool directory, uint64_t size, bool truncated);

    /**
     * Finds the subdirectories left in the data area of the FAT volume on @p device, which a format kept: each starts
     * with its "." and ".." entries. Their files are taken to be in clusters one after another, as most are; those
     * that are not come back damaged, and a file whose clusters run into another's is cut. With @p write, the FATs
     * are rebuilt for them and the top directories, whose names were in the root directory the format emptied, are
     * put in the root as SUBDIR.1, SUBDIR.2 and on; without it nothing is written.
     */
    scan_status scan_fat(const fs_device *device, bool write, scan_each each, void *context, scan_result *result);

    /**
     * The same on the exFAT volume on @p device: directories are the clusters that start with an entry set whose
     * checksum is right, and contiguous files come back whole.
     */
    scan_status scan_exfat(const fs_device *device, bool write, scan_each each, void *context, scan_result *result);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_UNFORMAT_SCAN_H