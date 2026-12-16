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
 * @file path.h
 * @brief Resolving DOS paths to their canonical form, as TRUENAME shows it.
 */

#ifndef DOS64_FS_PATH_H
#define DOS64_FS_PATH_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define FS_PATH_MAX 512  ///< Bytes of a resolved UTF-8 path, with its terminator.

    typedef enum
    {
        FS_PATH_OK = 0,
        FS_PATH_BAD_DRIVE,  ///< The drive letter is not A to Z.
        FS_PATH_INVALID,    ///< A forbidden character, a name of only dots, or ".." above the root.
        FS_PATH_TOO_LONG
    } fs_path_status;

    /** What a resolved path names. */
    typedef enum
    {
        FS_PATH_FILE,    ///< A file or directory on a drive: "C:\DOS\EDIT.COM".
        FS_PATH_DEVICE,  ///< A character device such as NUL or COM1: the result is the device name alone.
        FS_PATH_NETWORK  ///< A network path: "\\SERVER\SHARE\DIR".
    } fs_path_kind;

    /** Gives the current directory of a drive (0 for A:), starting with a backslash: "\" or "\DOS\BIN". */
    typedef const char *(*fs_current_directory)(void *context, int drive);

    /**
     * Resolves @p path against @p current_drive and the current directories, giving the canonical path: drive letter
     * upper case, backslashes, no "." or ".." and no trailing backslash except at the root. Names keep their case.
     * Wildcards are left alone for the caller to check.
     * @param drive Receives the drive (0 for A:), or -1 for devices and network paths.
     */
    fs_path_status fs_path_resolve(const char *path, int current_drive, fs_current_directory current_directory,
                                   void *context, char *out, size_t size, int *drive, fs_path_kind *kind);

    /**
     * Tells whether a name is a DOS character device: CON, PRN, AUX, NUL, CLOCK$, COM1 to COM4 or LPT1 to LPT3, in any
     * case, with or without an extension or a trailing colon. On success the upper case device name is stored in
     * @p device (9 bytes).
     */
    bool fs_device_name(const char *name, char *device);

    /** Says whether an upper case name, without a colon or extension, is a device besides DOS's own. */
    typedef bool (*fs_device_check)(const char *name);

    /** Makes fs_device_name() also ask @p check, for devices drivers added; NULL for DOS's own only. */
    void fs_path_set_device_check(fs_device_check check);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_FS_PATH_H