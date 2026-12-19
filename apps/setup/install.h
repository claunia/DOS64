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
 * @file install.h
 * @brief SETUP's installation: the components, the room they take, formatting, and copying them to a volume.
 *
 * The files come from a source, which on DOS64 is the drive SETUP runs from, through the system calls, and in the
 * tests a volume lib/fs reads. They go to a volume that lib/fs writes through the disk's sectors, as the partitions
 * SETUP makes have no drive letter until DOS64 starts again.
 */

#ifndef DOS64_SETUP_INSTALL_H
#define DOS64_SETUP_INSTALL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <fs/fs.h>
#include <fs/path.h>

#include "layout.h"

#ifdef __cplusplus
extern "C"
{
#endif

/// The cluster sizes the room a component takes is counted for: 512 bytes << i.
#define INSTALL_CLUSTER_SIZES 17

/// Where the loader is on the source, and goes on the EFI System partition and the system volume.
#define INSTALL_LOADER "EFI\\BOOT\\BOOTX64.EFI"

    /** A file or directory of the source. */
    typedef struct
    {
        char     name[FS_NAME_MAX];
        bool     directory;
        uint64_t size;
        uint8_t  attributes;
        fs_time  created, modified, accessed;
    } install_item;

    /** Called for each item of a directory; false stops the listing. */
    typedef bool (*install_found)(void *argument, const install_item *item);

    /** Where the files come from. Paths are from its root, without a leading backslash: "" is the root. */
    typedef struct
    {
        void *context;

        /** Calls @p found for each file and directory in @p path, "." and ".." aside. False when it is not there. */
        bool (*list)(void *context, const char *path, install_found found, void *argument);

        /** The item @p path names; false when there is none. */
        bool (*stat)(void *context, const char *path, install_item *item);

        /** Opens a file to read; NULL when it cannot. */
        void *(*open)(void *context, const char *path);

        /** Reads up to @p size bytes into @p buffer, @p done of them; 0 at the end. False on an error. */
        bool (*read)(void *file, void *buffer, size_t size, size_t *done);

        void (*close)(void *file);
    } install_source;

    typedef enum
    {
        INSTALL_SYSTEM,  ///< DOS64: the kernel, the shell, the loader and \DOS64.
        INSTALL_DEMOS,   ///< The VDM's demos, in \DEMOS.
        INSTALL_SDK,     ///< The SDK, in \DEV, and its samples built, in \SAMPLES.
        INSTALL_TESTS,   ///< DOS64's test programs, in \TESTS.
        INSTALL_COMPONENTS
    } install_component_id;

    /** A part of DOS64 that SETUP copies, or leaves out when it is optional. */
    typedef struct
    {
        const char        *name;   ///< As SETUP shows it.
        const char *const *paths;  ///< Its files and directories, from the root, ended by NULL.
        bool               required;
        bool               chosen;  ///< Installed; at first, as SETUP proposes.

        // What install_measure finds.
        bool     present;  ///< Some of its paths are on the source.
        uint64_t files, directories, bytes;
        uint64_t needed[INSTALL_CLUSTER_SIZES];  ///< Bytes it takes on a volume with clusters of 512 << i bytes.
    } install_component;

    /** Copies DOS64's components, as SETUP proposes them, to @p components. */
    void install_components(install_component components[INSTALL_COMPONENTS]);

    /** Counts the files and the room of each component on @p source. False when a directory cannot be read. */
    bool install_measure(const install_source *source, install_component components[INSTALL_COMPONENTS]);

    /** The bytes the chosen components take on a volume with clusters of @p cluster_size bytes. */
    uint64_t install_needed(const install_component components[INSTALL_COMPONENTS], uint32_t cluster_size);

    /** The bytes the chosen components hold. */
    uint64_t install_bytes(const install_component components[INSTALL_COMPONENTS]);

    /** The cluster size lib/fs gives a volume of @p fs of @p sectors sectors of @p sector_size bytes. */
    uint32_t install_cluster_size(layout_fs fs, uint32_t sector_size, uint64_t sectors);

    /** Writes an empty @p fs file system over @p device, which starts @p hidden sectors into its disk. */
    fs_status install_format(const fs_device *device, layout_fs fs, const char *label, uint64_t hidden);

    typedef enum
    {
        INSTALL_OK,
        INSTALL_READ_ERROR,   ///< A file of the source could not be read.
        INSTALL_WRITE_ERROR,  ///< The volume could not be written.
        INSTALL_FULL,         ///< The volume is full.
        INSTALL_NO_MEMORY,
        INSTALL_STOPPED  ///< The progress callback said to stop.
    } install_status;

    /** Called before each file and after each piece of one; false stops the copy. */
    typedef bool (*install_progress)(void *context, const char *path, uint64_t done, uint64_t total);

    /** Copying to a volume. */
    typedef struct
    {
        const install_source *source;
        fs_volume            *volume;
        install_progress      progress;
        void                 *context;
        uint64_t              done, total;          ///< Bytes copied, and to copy, for the progress callback.
        char                  failed[FS_PATH_MAX];  ///< The path that could not be copied.
    } install_job;

    /**
     * Copies the chosen components to the job's volume, each file as it is on the source, with its long name,
     * attributes and times. Files the volume has already are written over; other files are left as they are.
     */
    install_status install_copy(install_job *job, const install_component components[INSTALL_COMPONENTS]);

    /** Copies the source's file @p from to @p to on the job's volume, making the directories it is in. */
    install_status install_file(install_job *job, const char *from, const char *to);

    /** A sentence telling what @p status means. */
    const char *install_message(install_status status);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SETUP_INSTALL_H