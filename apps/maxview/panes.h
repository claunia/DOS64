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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file panes.h
 * @brief The pure rules of MAXVIEW's panes under the host's windows (D253): which pane the scroll bars
 *        drive, what a scroll event moves, and which window fills the desktop.
 *
 * Kept free of the view's types so the host's unit tests exercise them directly.
 */

#ifndef MAXVIEW_PANES_H
#define MAXVIEW_PANES_H

#include <stdbool.h>

#include <sapphire/sapphire.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Whether a window's scroll bars drive its tree: when the window is split and its tree has the
     *  selection frame, the contents' otherwise (D253). */
    static inline bool panes_bars_tree(bool split, bool active, bool tree_side)
    {
        return split && active && tree_side;
    }

    /** Whether a SAP_EVENT_SCROLLED part is a vertical one (D253). */
    static inline bool panes_part_vertical(int part)
    {
        return part == SAP_PART_UP || part == SAP_PART_DOWN || part == SAP_PART_PAGE_UP ||
               part == SAP_PART_PAGE_DOWN || part == SAP_PART_VSLIDER;
    }

    /** The window that fills the desktop after a SAP_EVENT_SIZED: @p i when its new rectangle is the
     *  desktop's, -1 when it was @p i and no longer is, @p full otherwise (D253). */
    static inline int panes_full_after(sap_rect desk, sap_rect r, int full, int i)
    {
        if(r.x == desk.x && r.y == desk.y && r.w == desk.w && r.h == desk.h) return i;

        return full == i ? -1 : full;
    }

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_PANES_H
