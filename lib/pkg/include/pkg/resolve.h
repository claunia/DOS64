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
 * @file resolve.h
 * @brief What installing or removing packages takes: the packages a request needs, in the order to install them, and
 * what stands in the way.
 */

#ifndef DOS64_PKG_RESOLVE_H
#define DOS64_PKG_RESOLVE_H

#include <stdbool.h>
#include <stdint.h>

#include <pkg/manifest.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** A package as resolving sees it: from a repository's index, or installed. */
    typedef struct
    {
        char                  name[PKG_NAME_MAX];
        char                  version[PKG_VERSION_MAX];
        const pkg_dependency *depends, *conflicts;
        uint32_t              depend_count, conflict_count;
    } pkg_info;

    typedef enum
    {
        PKG_RESOLVE_OK,
        PKG_RESOLVE_MISSING,    ///< No repository has the package, or one it needs.
        PKG_RESOLVE_VERSION,    ///< No version of it meets what a package needs of it.
        PKG_RESOLVE_CONFLICT,   ///< It conflicts with a package installed or to install.
        PKG_RESOLVE_NEEDED,     ///< Removing it: an installed package needs it.
        PKG_RESOLVE_PROTECTED,  ///< Removing DOS64 itself.
        PKG_RESOLVE_NOT_INSTALLED,
        PKG_RESOLVE_NO_MEMORY
    } pkg_resolve_status;

    /** What stands in the way: the package, and the one that needs it or conflicts with it, when there is one. */
    typedef struct
    {
        char           package[PKG_NAME_MAX];
        char           by[PKG_NAME_MAX];
        pkg_dependency need;  ///< What @p by needs of @p package, for PKG_RESOLVE_VERSION.
    } pkg_problem;

    /**
     * The packages of @p available to install for the packages named @p wanted, with those they need that are not
     * installed in a version that meets the need, each before the packages needing it: indexes of @p available in
     * @p order, which has room for @p available_count. A wanted package is taken in the newest version available; one
     * installed is upgraded only when it is wanted or a need asks for a newer version. The packages installed that stay
     * must keep what they need, and nothing may conflict.
     */
    pkg_resolve_status pkg_resolve_install(const pkg_info *available, uint32_t available_count,
                                           const pkg_info *installed, uint32_t installed_count,
                                           const char *const *wanted, uint32_t wanted_count, uint32_t *order,
                                           uint32_t *order_count, pkg_problem *problem);

    /** Whether the installed package @p name can be removed: not DOS64 itself, and not needed by another. */
    pkg_resolve_status pkg_resolve_remove(const pkg_info *installed, uint32_t installed_count, const char *name,
                                          pkg_problem *problem);

    /** A package's information, pointing into its manifest. */
    pkg_info pkg_info_of(const pkg_manifest *manifest);

    /** A sentence telling what stands in the way, as PKG prints it. */
    void pkg_resolve_message(pkg_resolve_status status, const pkg_problem *problem, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_PKG_RESOLVE_H