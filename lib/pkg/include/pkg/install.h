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
 * @brief Installed packages: their records in \DOS64\PACKAGES, and installing, upgrading, removing and verifying
 * them on any drive, DOS64's packages and FreeDOS's alike (D213).
 *
 * Each package installed has its record, \DOS64\PACKAGES\NAME.INI: its manifest, with every file it put and that
 * file's size and SHA-256, then
 *
 *     [Installed]
 *     Kind=DOS64 | FreeDOS
 *     Status=Installed | Incomplete
 *
 *     [Directories]
 *     <each directory the package made, which goes with it when it is empty>
 *
 * and for a FreeDOS package its LSM beside it, NAME.LSM. A record is written as Incomplete before the first file is
 * written and as Installed after the last, so that a package whose installing stopped half way can still be removed.
 *
 * A file belongs to one package. Installing refuses a package with a file another package owns, or a file there is
 * that no package owns and that differs from the package's, unless forced. Upgrading writes over the package's own
 * files, but a configuration file the user changed stays, and the new one goes beside it as NAME.NEW; the old
 * version's files that the new one drops go when unchanged. Removing deletes the files unchanged since they were
 * installed and the directories left empty that the package made or had its files in, and keeps the files the user
 * changed.
 *
 * FreeDOS's packages go in \FREEDOS, laid out as in their archives (BIN, DOC, HELP, NLS, APPINFO, PROGS...), their
 * sources (SOURCE) only when asked for.
 */

#ifndef DOS64_PKG_INSTALL_H
#define DOS64_PKG_INSTALL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pkg/index.h>
#include <pkg/manifest.h>
#include <pkg/zip.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// Where the records of the installed packages are.
#define PKG_RECORDS "DOS64\\PACKAGES"

/// Where FreeDOS's packages are installed.
#define PKG_FREEDOS_ROOT "FREEDOS"

    /**
     * The drive packages are installed on. Paths are from its root, with backslashes. Calls return false when they
     * fail; @p exists also when there is nothing at the path.
     */
    typedef struct
    {
        void *context;

        bool (*exists)(void *context, const char *path, bool *directory);
        bool (*make_directory)(void *context, const char *path);
        /** Removes an empty directory; false when it is not empty, or cannot be removed. */
        bool (*remove_directory)(void *context, const char *path);
        /** Removes a file, read-only or not. */
        bool (*remove)(void *context, const char *path);

        /** Opens a file to write, made or emptied. */
        void *(*create)(void *context, const char *path);
        bool (*write)(void *file, const void *data, size_t size);
        /** Closes a file written; false when what was written could not all be kept. */
        bool (*finish)(void *file);

        void *(*open)(void *context, const char *path);
        bool (*read)(void *file, void *buffer, size_t size, size_t *done);
        void (*close)(void *file);

        /** Calls @p found for each file's name in @p directory, its subdirectories aside; false stops. */
        bool (*list)(void *context, const char *directory, bool (*found)(void *argument, const char *name),
                     void *argument);
    } pkg_target;

    typedef enum
    {
        PKG_OK,
        PKG_IO_ERROR,  ///< The drive could not be read or written (the path in the report).
        PKG_CORRUPT,   ///< The package is damaged: a file is missing, or not what its manifest says.
        PKG_CONFLICT,  ///< Files of another package, or of no package, are in the way (in the report).
        PKG_NO_MEMORY,
        PKG_STOPPED,  ///< The progress callback stopped it; what was done is recorded.
        PKG_NOT_INSTALLED,
        PKG_PROTECTED,     ///< DOS64 itself, which is upgraded but never removed.
        PKG_NOT_A_PACKAGE  ///< No manifest, or for FreeDOS no LSM.
    } pkg_status;

    /** An installed package, as its record says. */
    typedef struct
    {
        pkg_manifest manifest;
        pkg_kind     kind;
        bool         complete;
        char (*directories)[PKG_PATH_MAX];
        uint32_t directory_count;
    } pkg_record;

    /** The installed packages of a drive. */
    typedef struct
    {
        pkg_record *records;
        uint32_t    count;
    } pkg_db;

    /** Paths, which a report lists. */
    typedef struct
    {
        char (*paths)[PKG_PATH_MAX];
        uint32_t count;
    } pkg_paths;

    /** What an operation did besides its work, and where it failed. */
    typedef struct
    {
        pkg_paths conflicts;  ///< PKG_CONFLICT: the files in the way.
        pkg_paths kept;       ///< Files the user changed, kept rather than removed.
        pkg_paths renewed;    ///< Configuration files the user changed, whose new version is NAME.NEW beside them.
        pkg_paths damaged;    ///< Verifying: the files missing or changed.
        char      failed[PKG_PATH_MAX];
    } pkg_report;

    /** Called before each file and as it is written; false stops. */
    typedef bool (*pkg_progress)(void *context, const char *path, uint64_t done, uint64_t total);

    typedef struct
    {
        pkg_progress progress;
        void        *context;
        bool         force;    ///< Write over files of no package that differ.
        bool         sources;  ///< FreeDOS: install SOURCE too.
    } pkg_options;

    /** Reads the records of the drive's installed packages. A drive without any has none. */
    pkg_status pkg_db_load(const pkg_target *target, pkg_db *db);

    void pkg_db_free(pkg_db *db);

    const pkg_record *pkg_db_find(const pkg_db *db, const char *name);

    /** The installed package that owns @p path, or NULL. */
    const pkg_record *pkg_db_owner(const pkg_db *db, const char *path);

    /**
     * Installs or upgrades a package from its archive: a DOS64 package with its manifest, or with @p kind
     * PKG_KIND_FREEDOS a FreeDOS package named @p name. The records in @p db are updated with it.
     */
    pkg_status pkg_install(const pkg_target *target, pkg_db *db, const pkg_zip *zip, pkg_kind kind, const char *name,
                           const pkg_options *options, pkg_report *report);

    /** Removes an installed package; whether others need it is pkg_resolve_remove's question. */
    pkg_status pkg_remove(const pkg_target *target, pkg_db *db, const char *name, const pkg_options *options,
                          pkg_report *report);

    /** Checks an installed package's files against its record, listing those missing or changed as damaged. */
    pkg_status pkg_verify_files(const pkg_target *target, const pkg_record *record, pkg_report *report);

    void pkg_report_free(pkg_report *report);

    /** A sentence telling what @p status means. */
    const char *pkg_message(pkg_status status);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_PKG_INSTALL_H