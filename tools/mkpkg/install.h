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
 * @brief Installs packages of a repository into a directory of the host, as the images are made.
 */

#ifndef DOS64_TOOLS_MKPKG_INSTALL_H
#define DOS64_TOOLS_MKPKG_INSTALL_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /**
     * Installs into @p root, a directory of the host taken as a drive's root, the packages named @p names of the
     * repository @p repository, a directory with INDEX.INI, with those they need, each before the packages needing it,
     * every package of the index when @p count is 0. Each is recorded in \DOS64\PACKAGES as PKG records it, so that
     * PKG on the drive knows it as installed. False, with why in @p error, when one cannot be.
     */
    bool mkpkg_install(const char *repository, const char *root, const char *const *names, int count, char *error,
                       size_t error_size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_TOOLS_MKPKG_INSTALL_H