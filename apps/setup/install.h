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
 * @brief SETUP's installation: the packages of the repository it installs from, the room they take, formatting, and
 * installing them on a volume.
 *
 * SETUP installs the packages of the repository on the medium it runs from, \PACKAGES (D213, D217): its index,
 * INDEX.INI, lists them, and SETUP offers DOS64's own, DOS64 itself required and the others to choose. It reads them
 * through a source, which on DOS64 is the drive SETUP runs from, through the system calls, and in the tests a volume
 * lib/fs reads. They are installed with lib/pkg, and recorded as PKG records them, on a volume that lib/fs writes
 * through the disk's sectors, as the partitions SETUP makes have no drive letter until DOS64 starts again.
 */

#ifndef DOS64_SETUP_INSTALL_H
#define DOS64_SETUP_INSTALL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <fs/fs.h>
#include <fs/path.h>
#include <pkg/index.h>
#include <pkg/manifest.h>

#include "layout.h"

#ifdef __cplusplus
extern "C"
{
#endif

/// The cluster sizes the room a component takes is counted for: 512 bytes << i.
#define INSTALL_CLUSTER_SIZES 17

/// Where the loader is on the source, and goes on the EFI System partition and the system volume.
#define INSTALL_LOADER "EFI\\BOOT\\BOOTX64.EFI"

/// Where it goes instead on an EFI System partition whose \EFI\BOOT holds another system's loader, which stays.
#define INSTALL_OWN_LOADER "EFI\\DOS64\\BOOTX64.EFI"

/// The repository SETUP installs from, on the source.
#define INSTALL_REPOSITORY "PACKAGES"

/// What SETUP offers of the repository's packages, beside its index, signed as it is.
#define INSTALL_CHOICES "SETUP.INI"

/// The public keys that sign the repository, on the source.
#define INSTALL_KEYS "DOS64\\PKGKEYS"

/// The file whose presence makes the first start of the DOS64 installed run CONFIGURE, in the root, and the line of
/// AUTOEXEC.BAT that runs it, which CONFIGURE takes out with the file once it is left.
#define INSTALL_FIRST_BOOT      "1STBOOT"
#define INSTALL_FIRST_BOOT_LINE "IF EXIST C:\\1STBOOT CONFIGURE"
#define INSTALL_AUTOEXEC        "AUTOEXEC.BAT"
/** PKG's own line for the additional programs (D247), which it takes out with the last of them. */
#define INSTALL_APPS_PATH_LINE  "PATH %PATH%;C:\\APPS\\BIN"
#define INSTALL_CONFIG          "CONFIG.SYS"

/// The most packages SETUP offers.
#define INSTALL_MAX_COMPONENTS 128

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

        /** Reads exactly @p size bytes at @p offset, as a package's archive is read; false when it cannot. */
        bool (*read_at)(void *file, uint64_t offset, void *buffer, size_t size);

        void (*close)(void *file);
    } install_source;

    /** A package of the repository that SETUP installs, or leaves out when it is optional. */
    typedef struct
    {
        const pkg_index_entry *entry;  ///< Its index entry: name, version, title, file, size and SHA-256.
        pkg_manifest           manifest;
        bool                   required;  ///< Always installed: DOS64 itself, and what SETUP.INI requires.
        bool                   proposed;  ///< Chosen at first, as SETUP.INI says.
        bool                   chosen;    ///< Installed.

        // What its manifest says it takes.
        uint64_t files, directories, bytes;
        uint64_t needed[INSTALL_CLUSTER_SIZES];  ///< Bytes it takes on a volume with clusters of 512 << i bytes.
    } install_component;

    /** The repository's packages SETUP offers. */
    typedef struct
    {
        pkg_index         index;
        bool              verified;  ///< Its index's signature verified with a key of the source's.
        install_component components[INSTALL_MAX_COMPONENTS];
        int               count;
    } install_set;

    typedef enum
    {
        INSTALL_OK,
        INSTALL_READ_ERROR,   ///< A file of the source could not be read.
        INSTALL_WRITE_ERROR,  ///< The volume could not be written.
        INSTALL_FULL,         ///< The volume is full.
        INSTALL_NO_MEMORY,
        INSTALL_STOPPED,        ///< The progress callback said to stop.
        INSTALL_NO_REPOSITORY,  ///< The source has no \PACKAGES with an index, or it offers no DOS64.
        INSTALL_UNTRUSTED,      ///< A signature does not verify with a key of the source's, or a package is unsigned.
        INSTALL_DAMAGED         ///< A package is not as its index describes it, or cannot be read as one.
    } install_status;

    /**
     * Reads the repository of @p source into @p set: its index, its signature checked with the source's keys, and for
     * each of DOS64's packages its manifest and the room it takes. SETUP.INI, beside the index and signed as it is,
     * says which are required, which chosen at first and which only offered; DOS64 is always required, and a package
     * SETUP.INI does not name is offered. The file that could not be read or trusted goes in @p failed.
     */
    install_status install_read(const install_source *source, install_set *set, char *failed, size_t failed_size);

    void install_set_free(install_set *set);

    /**
     * Reads SETUP.INI's @p text: in its [Packages] section, each line "NAME=Required", "NAME=Chosen" or "NAME=Offered"
     * sets the component of that name, when the repository has it. Other sections, comments after ";" and names the
     * repository has not are left alone.
     */
    void install_choices(install_set *set, const char *text);

    /** The component of the package @p name, or NULL. */
    install_component *install_find(install_set *set, const char *name);

    /** Chooses the packages that the chosen ones need, as they are installed with them, and DOS64 itself. */
    void install_close(install_set *set);

    /**
     * Chooses @p component, with the packages it needs, or leaves it out, with those that need it, as the SDK's
     * libraries do the SDK. A required one, and what it needs, stays chosen.
     */
    void install_choose(install_set *set, install_component *component, bool chosen);

    /** The bytes the chosen components take on a volume with clusters of @p cluster_size bytes. */
    uint64_t install_needed(const install_set *set, uint32_t cluster_size);

    /** The bytes the chosen components hold. */
    uint64_t install_bytes(const install_set *set);

    /**
     * The bytes of @p needed that the chosen components' files on @p target take already, as a drive that keeps its
     * files has them: they are written over, so only the rest needs its free space.
     */
    uint64_t install_present(const install_set *set, const install_source *target, uint32_t cluster_size);

    /** The cluster size lib/fs gives a volume of @p fs of @p sectors sectors of @p sector_size bytes. */
    uint32_t install_cluster_size(layout_fs fs, uint32_t sector_size, uint64_t sectors);

    /** Writes an empty @p fs file system over @p device, which starts @p hidden sectors into its disk. */
    fs_status install_format(const fs_device *device, layout_fs fs, const char *label, uint64_t hidden);

    /** Called before each file and after each piece of one; false stops the installation. */
    typedef bool (*install_progress)(void *context, const char *path, uint64_t done, uint64_t total);

    /** Installing on a volume. */
    typedef struct
    {
        const install_source *source;
        fs_volume            *volume;
        install_progress      progress;
        void                 *context;
        uint64_t              done, total;          ///< Bytes written, and to write, for the progress callback.
        char                  failed[FS_PATH_MAX];  ///< The package or path that could not be installed.
        bool                  apps_bin;             ///< A package installed has programs in \APPS\BIN.
    } install_job;

    /**
     * Installs the chosen packages on the job's volume, each before those needing it, as PKG does: each checked
     * against its index entry and its signature, written with lib/pkg over what the volume has, and recorded in
     * \DOS64\PACKAGES. The user's other files are left as they are.
     */
    install_status install_packages(install_job *job, const install_set *set);

    /** Copies the source's file @p from to @p to on the job's volume, making the directories it is in. */
    install_status install_file(install_job *job, const char *from, const char *to);

    /**
     * Prepares the first start of the DOS64 installed on the job's volume: AUTOEXEC.BAT, made when there is none, gets
     * INSTALL_FIRST_BOOT_LINE at its end, unless it names INSTALL_FIRST_BOOT already, and INSTALL_FIRST_BOOT is made in
     * the root. CONFIGURE, run by that line while the file is there, takes both away when it is left. When
     * install_packages() installed programs in \APPS\BIN, INSTALL_APPS_PATH_LINE goes before it.
     */
    install_status install_first_boot(install_job *job);

    /**
     * Gives the DOS64 installed on the job's volume its file systems (D392): CONFIG.SYS, made when there is none, gets
     * the IFS= lines of FAT.IFS, EXFAT.IFS, UDF.IFS and CDFS.IFS it lacks at its start, the volume's own file system's
     * first and UDF.IFS before CDFS.IFS.
     */
    install_status install_file_systems(install_job *job);

    /** A sentence telling what @p status means. */
    const char *install_message(install_status status);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SETUP_INSTALL_H