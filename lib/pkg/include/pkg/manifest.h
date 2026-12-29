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
 * @file manifest.h
 * @brief A package's manifest, PACKAGE.INI: what the package is, what it needs, where its source is, and every file it
 * holds with its size and SHA-256; and versions, compared as packages' are.
 *
 * The manifest is text, in UTF-8:
 *
 *     [Package]
 *     Name=SDK
 *     Version=0.01
 *     Title=DOS64 SDK
 *     Description=clang, lld and the libraries for building programs on DOS64
 *     Group=Development
 *     Licenses=Apache-2.0 WITH LLVM-exception, BSD-3-Clause
 *     Depends=DOS64 >= 0.01
 *     Conflicts=
 *     Repository=https://example.org/dos64.git
 *     Commit=0123456789abcdef0123456789abcdef01234567
 *
 *     [Sources]
 *     third_party/llvm-project=0123456789abcdef0123456789abcdef01234567
 *
 *     [Groups]
 *     Shortcut=Main|Sapphire Paint|C:\APPS\PAINT\PAINT.APP
 *
 *     [Files]
 *     <SHA-256 in hexadecimal> <size> <flags> <path>
 *
 * A file's flags are "-", or "c" for a configuration file, which an upgrade does not write over when the user has
 * changed it. Paths are from the drive's root, with backslashes. Lines starting with ';' are comments.
 *
 * [Groups] names the shortcuts the package adds to MAXVIEW's program groups when it is installed (D470): the
 * group's name, the shortcut's label and its command, separated by '|'. The shortcut is appended to the group
 * when it exists and the group is created when it does not; removing the package takes them out again.
 */

#ifndef DOS64_PKG_MANIFEST_H
#define DOS64_PKG_MANIFEST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define PKG_NAME_MAX    32  ///< A package's name: letters, digits, '-' and '_'.
#define PKG_VERSION_MAX 32
#define PKG_PATH_MAX    512
#define PKG_TEXT_MAX    1024  ///< Description, licenses and other free text.

/// The file of a package's manifest, in its archive and among the installed packages' records.
#define PKG_MANIFEST_FILE "PACKAGE.INI"

/// The package that is DOS64 itself, which is upgraded but never removed.
#define PKG_SYSTEM "DOS64"

    /** How a dependency's version is compared. */
    typedef enum
    {
        PKG_ANY,  ///< Any version.
        PKG_EQUAL,
        PKG_LESS,
        PKG_LESS_EQUAL,
        PKG_GREATER,
        PKG_GREATER_EQUAL
    } pkg_relation;

    typedef struct
    {
        char         name[PKG_NAME_MAX];
        pkg_relation relation;
        char         version[PKG_VERSION_MAX];
    } pkg_dependency;

    /** A submodule or other source the package is built from, at a commit. */
    typedef struct
    {
        char path[PKG_PATH_MAX];
        char commit[48];
    } pkg_source;

    typedef struct
    {
        char     path[PKG_PATH_MAX];
        uint64_t size;
        uint8_t  sha256[32];
        bool     config;  ///< Kept when the user changed it.
    } pkg_file;

    /** A shortcut the package adds to one of MAXVIEW's program groups (D470): the group's name, the shortcut's
     *  label and the command it runs. The sizes are MAXVIEW's own (apps/maxview/groups.h), so what a package
     *  declares is what MAXVIEW can hold. */
    typedef struct
    {
        char group[64];
        char label[64];
        char command[PKG_PATH_MAX];
    } pkg_group_shortcut;

    typedef struct
    {
        char name[PKG_NAME_MAX];
        char version[PKG_VERSION_MAX];
        char title[128];
        char description[PKG_TEXT_MAX];
        char group[64];
        char licenses[PKG_TEXT_MAX];
        char repository[PKG_PATH_MAX];
        char commit[48];

        pkg_dependency *depends, *conflicts;
        uint32_t        depend_count, conflict_count;
        pkg_source     *sources;
        uint32_t        source_count;
        pkg_file       *files;
        uint32_t        file_count, file_capacity;

        pkg_group_shortcut *shortcuts;
        uint32_t            shortcut_count;
    } pkg_manifest;

    /** Empties @p manifest. */
    void pkg_manifest_init(pkg_manifest *manifest);

    void pkg_manifest_free(pkg_manifest *manifest);

    /**
     * Reads a manifest from @p text; false, with what is wrong and on which line in @p error, when it cannot be.
     * A manifest needs its name and version; the rest may be missing.
     */
    bool pkg_manifest_parse(const char *text, pkg_manifest *manifest, char *error, size_t error_size);

    /** The manifest as text, from malloc; NULL without memory. */
    char *pkg_manifest_format(const pkg_manifest *manifest);

    /** Adds a file; false without memory. */
    bool pkg_manifest_add_file(pkg_manifest *manifest, const char *path, uint64_t size, const uint8_t sha256[32],
                               bool config);

    /** The file at @p path, its case ignored in ASCII; NULL when the package has none. */
    const pkg_file *pkg_manifest_find_file(const pkg_manifest *manifest, const char *path);

    /** Whether @p name is a package's name: 1 to 31 letters, digits, '-' and '_'. */
    bool pkg_name_valid(const char *name);

    /** Compares packages' names, whose case does not matter. */
    int pkg_name_compare(const char *a, const char *b);

    /**
     * Reads a list of dependencies, "NAME", "NAME >= 1.0", separated by commas, into an array from malloc; false when
     * one is wrong.
     */
    bool pkg_dependencies_parse(const char *text, pkg_dependency **list, uint32_t *count);

    /** Writes a list of dependencies as pkg_dependencies_parse reads it. */
    void pkg_dependencies_format(const pkg_dependency *list, uint32_t count, char *out, size_t size);

    /**
     * Compares versions: below 0 when @p a is older, 0 when they are the same, above 0 when it is newer. Runs of digits
     * compare as numbers and runs of letters as text, case ignored, other characters only separate them; a version
     * that goes on is newer, but '~' makes it older, as 1.0~rc1 is older than 1.0.
     */
    int pkg_version_compare(const char *a, const char *b);

    /** Whether @p version meets @p dependency's relation. */
    bool pkg_version_satisfies(const char *version, const pkg_dependency *dependency);

    /** SHA-256 of @p size bytes. */
    void pkg_sha256(const void *data, size_t size, uint8_t digest[32]);

    /** SHA-256 in pieces: start, add, finish. The state is from malloc; NULL without memory. */
    void *pkg_sha256_start(void);
    void  pkg_sha256_add(void *state, const void *data, size_t size);
    void  pkg_sha256_finish(void *state, uint8_t digest[32]);

    /** A digest in hexadecimal, 64 digits and a zero. */
    void pkg_hex(const uint8_t digest[32], char out[65]);

    /** Reads 64 hexadecimal digits; false when they are not. */
    bool pkg_unhex(const char *text, uint8_t digest[32]);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_PKG_MANIFEST_H