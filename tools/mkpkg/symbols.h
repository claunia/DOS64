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
 * @file symbols.h
 * @brief mkpkg's debug files (D379): the GUID and age of an image's debug directory, its path in the symbol tree, and
 * the debug package of a package.
 *
 * DOS64's images are split by llvm-objcopy into the file shipped and NAME.DBG, which both keep the image's CodeView
 * (RSDS) entry. The symbol tree, \DOS64\SYMBOLS, holds each debug file at <image's file name>\<GUID><age>\<base
 * name>.DBG, the GUID as 32 hexadecimal digits (its first three fields as numbers, then its eight bytes) and the age in
 * hexadecimal without leading zeros. The debug package of NAME is NAME-DBG, with the debug files of NAME's images,
 * depending on NAME at exactly its version.
 */

#ifndef DOS64_TOOLS_MKPKG_SYMBOLS_H
#define DOS64_TOOLS_MKPKG_SYMBOLS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pkg/manifest.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// The suffix of a debug package's name.
#define MKPKG_DEBUG_SUFFIX "-DBG"

/// Where the symbol tree is on a drive, from its root.
#define MKPKG_SYMBOL_TREE "DOS64\\SYMBOLS"

    /** What mkpkg needs to know of an image. */
    typedef struct
    {
        char key[41];             ///< <GUID><age>, empty when the image has no CodeView entry.
        bool has_debug_sections;  ///< It has sections whose names start with ".debug_".
    } mkpkg_image;

    /**
     * Reads the PE32+ image of @p size bytes at @p data: false when it is not one. An image without a debug directory
     * or a CodeView entry in it is read with an empty key.
     */
    bool mkpkg_image_read(const uint8_t *data, size_t size, mkpkg_image *image);

    /** mkpkg_image_read on the file @p path: false when it cannot be read or is not a PE32+ image. */
    bool mkpkg_image_read_file(const char *path, mkpkg_image *image);

    /**
     * The path of the debug file of the image named @p file_name (its name only, "FORMAT.EXE") whose key is @p key, in
     * a symbol tree: FORMAT.EXE<separator><key><separator>FORMAT.DBG, ".dbg" when the name has small letters. False
     * when it does not fit in @p size.
     */
    bool mkpkg_symbol_path(const char *file_name, const char *key, char separator, char *out, size_t size);

    /**
     * The manifest of @p package's debug package, without files: NAME-DBG at the same version, depending on NAME at
     * exactly that version, with its licenses, repository, commit and sources. Its dependency list is from malloc:
     * free it with mkpkg_debug_manifest_free(). False when the name would be too long.
     */
    bool mkpkg_debug_manifest(const pkg_manifest *package, pkg_manifest *debug);

    void mkpkg_debug_manifest_free(pkg_manifest *debug);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_TOOLS_MKPKG_SYMBOLS_H