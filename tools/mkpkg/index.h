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
 * @file index.h
 * @brief mkpkg's repository indexes: the index of a directory of DOS64's and FreeDOS's packages.
 */

#ifndef DOS64_TOOLS_MKPKG_INDEX_H
#define DOS64_TOOLS_MKPKG_INDEX_H

#include <stdbool.h>
#include <stddef.h>

#include <pkg/index.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /**
     * Makes the index of @p directory, titled @p title: an entry for each DOS64 package (.PKG), from its PACKAGE.INI,
     * and each FreeDOS package (.ZIP), from its APPINFO\NAME.LSM, in name order, with each file's size and SHA-256.
     * Other files are passed over. False, with which package and why in @p error, when one cannot be read.
     */
    bool mkpkg_index_directory(const char *directory, const char *title, pkg_index *index, char *error,
                               size_t error_size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_TOOLS_MKPKG_INDEX_H