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
 * @file definition.h
 * @brief mkpkg's package definitions, packages/NAME.INI: a package's manifest without its version, the staged paths
 * it owns, and its components' licenses.
 *
 * A definition is an INI file: [Package] as a manifest has it (D213), [Paths] with one path of the staged tree a line,
 * and [Licenses] with "component = SPDX identifier : license file from the repository's root" a line. A staged file
 * belongs to the package with the longest path that holds it.
 */

#ifndef DOS64_TOOLS_MKPKG_DEFINITION_H
#define DOS64_TOOLS_MKPKG_DEFINITION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pkg/manifest.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct
    {
        char component[64];
        char spdx[192];
        char file[PKG_PATH_MAX];  ///< From the repository's root, with slashes.
    } mkpkg_license;

    typedef struct
    {
        pkg_manifest manifest;  ///< With the version given, and no files.
        char (*paths)[PKG_PATH_MAX];
        uint32_t       path_count;
        mkpkg_license *licenses;
        uint32_t       license_count;
    } mkpkg_definition;

    /**
     * Reads a definition, giving the package @p version; false with what is wrong in @p error. One without [Paths] has
     * no paths, until mkpkg_definition_add_paths() gives it the build's.
     */
    bool mkpkg_definition_parse(const char *text, const char *version, mkpkg_definition *definition, char *error,
                                size_t error_size);

    /**
     * Adds the paths of @p text, one a line, to those of the definition's [Paths]: the files of a package that only the
     * build knows. False with what is wrong in @p error.
     */
    bool mkpkg_definition_add_paths(mkpkg_definition *definition, const char *text, char *error, size_t error_size);

    void mkpkg_definition_free(mkpkg_definition *definition);

    /**
     * The definition owning the staged file @p path, with backslashes: the one with the longest path equal to it or
     * holding it, its case ignored; -1 when none does.
     */
    int mkpkg_owner(const mkpkg_definition *definitions, uint32_t count, const char *path);

    /**
     * Two definitions that name the same path, which would leave its owner to chance: false, with them in @p error.
     */
    bool mkpkg_paths_distinct(const mkpkg_definition *definitions, uint32_t count, char *error, size_t error_size);

    /** The SPDX identifiers of the licenses, each once, separated by ", ". */
    void mkpkg_licenses_field(const mkpkg_definition *definition, char *out, size_t size);

    /** The path in the package of a component's license text: DOS64\LICENSES\NAME\component.TXT. */
    void mkpkg_license_path(const mkpkg_definition *definition, const mkpkg_license *license, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_TOOLS_MKPKG_DEFINITION_H