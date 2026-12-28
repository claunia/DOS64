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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file icons.h
 * @brief MAXVIEW's icons: its own drawings in colour, SVG resources (D344), loaded once at start-up.
 *
 * The icons are DATA resources of maxview.srs, 32x32 SVGs in true colour, each with its selected
 * variant (the same drawing with every colour inverted) at the next resource number. icons_load()
 * fetches them all once, so drawing never asks the host for a resource again.
 */

#ifndef MAXVIEW_ICONS_H
#define MAXVIEW_ICONS_H

#include <stdbool.h>

#include <sapphire/sapphire.h>

#include "items.h"
#include "surface.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define ICONS_SETS    16
#define ICONS_GENERIC 7  ///< The set of programs and documents of no set of their own.
#define ICON_SIZE     32  ///< Every icon is a 32x32 SVG.

    /** The name of set @p set, as the Configure Application dialog shows it. */
    const char *icons_name(int set);

    /** Loads every icon resource once. Call at start-up, after mv_strings_load(). */
    void icons_load(sap_handle *h);

    /** Draws set @p set's application icon, or its document icon when @p document, in the 32x32 cell
     *  at @p x, @p y; the selected variant when @p inverted. A set out of range is the generic one. */
    void icons_draw(surface *g, int set, bool document, int x, int y, bool inverted);

    /** Draws the folder icon in the 32x32 cell at @p x, @p y. */
    void icons_draw_folder(surface *g, int x, int y, bool inverted);

    /** Draws the desktop's Computer icon in the 32x32 cell at @p x, @p y. */
    void icons_draw_computer(surface *g, int x, int y, bool inverted);

    /** Draws the icon of a program group whose window is closed in the 32x32 cell at @p x, @p y. */
    void icons_draw_group(surface *g, int x, int y, bool inverted);

    /** Draws the desktop's Control Panel icon in the 32x32 cell at @p x, @p y. */

    /** Draws drive @p kind's icon in the 32x32 cell at @p x, @p y, with its letter (the first
     *  character of @p name) on its white plate. */
    void icons_draw_drive(surface *g, drive_kind kind, const char *name, int x, int y, bool inverted);

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_ICONS_H
