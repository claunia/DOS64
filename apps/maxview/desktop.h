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
 * @file desktop.h
 * @brief The desktop's own layout under MAXVIEW's windows (D402): the cells of its icons, and the
 *        rectangle its windows float at over the background.
 */

#ifndef MAXVIEW_DESKTOP_H
#define MAXVIEW_DESKTOP_H

#include <stdbool.h>

#include <sapphire/sapphire.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define DESKTOP_ICON_SIZE   32  ///< The desktop icons' size, as the file icons'.
#define DESKTOP_ICON_MARGIN 8  ///< The icon cell's distance from the desktop's top left corner.
#define DESKTOP_LABEL_CHARS 11 ///< The characters the icons' column has room for under each icon.

    /** The Computer icon's cell on the desktop: the icon at the top left, its label centered under it. */
    static inline sap_rect desktop_icon_cell(sap_rect desk, int label_w, int line_h)
    {
        int w = label_w > DESKTOP_ICON_SIZE ? label_w : DESKTOP_ICON_SIZE;

        return (sap_rect){desk.x + DESKTOP_ICON_MARGIN, desk.y + DESKTOP_ICON_MARGIN, w,
                          DESKTOP_ICON_SIZE + 4 + line_h};
    }

    /** The cell of the desktop's icon number @p slot (D452): Computer is 0, and the others go down below it, then in
     *  the next column. Every cell is as wide as @p label_w asks for. */
    static inline sap_rect desktop_icon_slot(sap_rect desk, int label_w, int line_h, int slot)
    {
        sap_rect c    = desktop_icon_cell(desk, label_w, line_h);
        int      rows = (desk.h - DESKTOP_ICON_MARGIN) / (c.h + DESKTOP_ICON_MARGIN);

        if(rows < 1) rows = 1;

        c.x += slot / rows * (c.w + DESKTOP_ICON_MARGIN);
        c.y += slot % rows * (c.h + DESKTOP_ICON_MARGIN);

        return c;
    }

    /** Whether the point @p x, @p y falls in the Computer icon's cell. */
    static inline bool desktop_icon_hit(sap_rect desk, int label_w, int line_h, int x, int y)
    {
        sap_rect c = desktop_icon_cell(desk, label_w, line_h);

        return x >= c.x && y >= c.y && x < c.x + c.w && y < c.y + c.h;
    }

    /** The offset from the desktop's left edge where the windows start, leaving the icon column free:
     *  the margin, the cell, and the margin and gap on its right. */
    static inline int desktop_icon_column(int label_w)
    {
        int cell = label_w > DESKTOP_ICON_SIZE ? label_w : DESKTOP_ICON_SIZE;

        return 3 * DESKTOP_ICON_MARGIN + cell;
    }

    /** The rectangle of the first of MAXVIEW's windows when they float over the desktop's background
     *  (D402): three fifths of the width the icon column leaves free and half the desktop's height, at
     *  the top left of the free area, so the background the host draws whole shows around the windows.
     *  The others cascade from it. */
    static inline sap_rect desktop_float_rect(sap_rect desk, int left)
    {
        int w = (desk.w - left) * 3 / 5;
        int h = desk.h / 2;

        if(w < DESKTOP_ICON_SIZE) w = DESKTOP_ICON_SIZE;
        if(h < DESKTOP_ICON_SIZE) h = DESKTOP_ICON_SIZE;
        if(w > desk.w - left - DESKTOP_ICON_MARGIN) w = desk.w - left - DESKTOP_ICON_MARGIN;
        if(h > desk.h - 2 * DESKTOP_ICON_MARGIN) h = desk.h - 2 * DESKTOP_ICON_MARGIN;

        return (sap_rect){desk.x + left + DESKTOP_ICON_MARGIN, desk.y + DESKTOP_ICON_MARGIN, w, h};
    }

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_DESKTOP_H
