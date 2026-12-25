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
 * @file icons.h
 * @brief MAXVIEW's icon sets: an application's icon and its documents' for each kind of program the ViewMAX User
 *        Guide's chapter 5 names, in MAXVIEW's own drawings.
 */

#ifndef MAXVIEW_ICONS_H
#define MAXVIEW_ICONS_H

#include <stdbool.h>

#include "sap_compat.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define ICONS_SETS    16
#define ICONS_GENERIC 7  ///< The set of programs and documents of no set of their own.

    /** The name of set @p set, as the Configure Application dialog shows it. */
    const char *icons_name(int set);

    /** Draws set @p set's application icon, or its document icon when @p document, in the 32x24 cell at @p x, @p y;
     *  white on black when @p inverted. A set out of range is the generic one. */
    void icons_draw(gfx_surface *g, int set, bool document, int x, int y, bool inverted);

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_ICONS_H