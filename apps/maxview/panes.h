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

#define PANES_TREE_W       226  ///< A tree's width until its split is dragged.
#define PANES_TREE_MIN     64   ///< The least a drag leaves to the tree.
#define PANES_CONTENTS_MIN 100  ///< The least the tree leaves to the contents: a column of icons.
#define PANES_GRIP         2    ///< How far from the line between the panes a press still takes it, on each side.

    /** The width of the tree in a split window whose content is @p width wide, when @p wanted was asked for, 0 for the
     *  usual width: both panes keep their least, the contents giving way when there is no room for both (D453). */
    static inline int panes_tree_width(int wanted, int width)
    {
        if(wanted <= 0) wanted = PANES_TREE_W;
        if(wanted > width - 1 - PANES_CONTENTS_MIN) wanted = width - 1 - PANES_CONTENTS_MIN;
        if(wanted < PANES_TREE_MIN) wanted = PANES_TREE_MIN;
        if(wanted > width - 1) wanted = width - 1;

        return wanted > 0 ? wanted : 0;
    }

    /** Whether @p x, @p y is on the line at the left of the pane @p contents of a split window (D453). */
    static inline bool panes_on_split(sap_rect contents, int x, int y)
    {
        int line = contents.x - 1;

        return x >= line - PANES_GRIP && x <= line + PANES_GRIP && y >= contents.y && y < contents.y + contents.h;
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

    /** Moves window @p i to the top of a z-order list of @p n window indices, bottom to top (D253). */
    static inline void panes_zorder_top(int *zorder, int n, int i)
    {
        int at = 0;

        while(at < n && zorder[at] != i) at++;

        if(at == n) return;

        for(int k = at; k < n - 1; k++) zorder[k] = zorder[k + 1];

        zorder[n - 1] = i;
    }

    /** Removes window @p i from a z-order list of @p n window indices, bottom to top: the windows above it
     *  in the array shift down one and the list's new length goes back in @p n (D253). */
    static inline void panes_zorder_remove(int *zorder, int *n, int i)
    {
        int at = 0;

        while(at < *n && zorder[at] != i) at++;

        if(at == *n) return;

        for(int k = at; k < *n - 1; k++) zorder[k] = zorder[k + 1];

        (*n)--;

        for(int k = 0; k < *n; k++)
            if(zorder[k] > i) zorder[k]--;
    }

    /** An index's fix-up after the window @p removed leaves the array: -1 when it was that window, else the
     *  index shifted down when it was above it (D253). */
    static inline int panes_index_after_remove(int idx, int removed)
    {
        if(idx == removed) return -1;

        return idx > removed ? idx - 1 : idx;
    }

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_PANES_H
