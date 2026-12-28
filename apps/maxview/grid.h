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
 * @file grid.h
 * @brief Where a MAXVIEW window puts its items: icons in rows of cells, or text a line each, and which is under a
 * point.
 */

#ifndef MAXVIEW_GRID_H
#define MAXVIEW_GRID_H

#include "surface.h"
#include "ui.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define GRID_ICON_W 96  ///< A cell of an icon and its name, in the system font.
#define GRID_SHORTCUT_W 136  ///< A cell of a group's shortcut: its label is not a file's name, and takes 17 characters.
#define GRID_ICON_H 52  ///< The 32-pixel icon (icons.h), its name under it, and their margins.
#define GRID_TEXT_H ui_line_h  ///< A text row's height: the system font's line height (D269).

    typedef struct
    {
        sap_rect area;
        int      cell_w, cell_h;
        int      columns;  ///< Cells across.
        int      rows;     ///< Rows that fit, whole.
    } grid;

    /** Icons in @p area, as many across as fit; text, a line each, when @p text. */
    grid grid_make(sap_rect area, bool text);

    /** Icons in @p area in cells at least @p cell_w wide, as many across as fit, sharing what is left over. */
    grid grid_make_icons(sap_rect area, int cell_w);

    /** Rows @p count items take. */
    int grid_total_rows(const grid *g, int count);

    /** Where item @p index is drawn with row @p top at the top; partly outside the area at its bottom edge. */
    sap_rect grid_cell(const grid *g, int index, int top);

    /** The item at @p x, @p y with row @p top at the top, or -1. */
    int grid_at(const grid *g, int top, int count, int x, int y);

    /** The first row to show so that item @p index is in view, from @p top as it is. */
    int grid_scroll_to(const grid *g, int top, int index);

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_GRID_H