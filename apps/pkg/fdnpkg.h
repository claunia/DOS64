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
 * @file fdnpkg.h
 * @brief FreeDOS's FDNPKG.CFG: the repositories its REPO lines name, each a group of FreeDOS's packages.
 */

#ifndef DOS64_PKG_FDNPKG_H
#define DOS64_PKG_FDNPKG_H

#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /**
     * The locations FDNPKG.CFG's @p text names on its "REPO location" lines, the keyword in any case, comments (#)
     * and other settings passed over, each without the separator at its end, up to @p most of them, each of
     * @p size bytes, into @p locations; how many there are. A location too long for @p size is passed over.
     */
    int fdnpkg_repositories(const char *text, char *locations, size_t size, int most);

    /**
     * The name of the repository at @p location for the set named @p prefix: the prefix, a hyphen and the location's
     * last part in capitals, as FD-BASE for .../1.3/base, cut to @p size.
     */
    void fdnpkg_repository_name(const char *prefix, const char *location, char *name, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_PKG_FDNPKG_H