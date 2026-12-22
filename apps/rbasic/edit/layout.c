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
 * @file layout.c
 * @brief The windows' rows, and Alt+Plus and Alt+Minus (D336).
 */

#include "edit/layout.h"

void rbe_layout_init(rbe_layout *l, int rows)
{
    // On 25 rows: the View window's title and 19 rows, the Immediate window's title and 2 (measured).
    l->views     = 1;
    l->immediate = 2;
    l->view[0]   = rows - 2 - 1 - l->immediate - 1;
    l->view[1]   = 0;
}

void rbe_layout_split(rbe_layout *l, bool split)
{
    if(split && l->views == 1)
    {
        int total  = l->view[0] + 1;  // Both windows' rows, a title each.
        l->view[0] = total / 2 - 1;
        l->view[1] = total - total / 2 - 1;
        l->views   = 2;
    }
    else if(!split && l->views == 2)
    {
        l->view[0] += l->view[1] + 1;
        l->view[1] = 0;
        l->views   = 1;
    }
}

/** The rows of text of window @p w, and their least and most. */
static int *rows_of(rbe_layout *l, int w, int *least, int *most)
{
    *least = w == 2 ? 0 : 1;
    *most  = w == 2 ? RBE_IMMEDIATE_MAX : 1000;
    return w == 2 ? &l->immediate : &l->view[w];
}

bool rbe_layout_grow(rbe_layout *l, int active, int rows)
{
    if(active < 0 || active > 2 || (active == 1 && l->views < 2)) return false;

    // The window below gives or takes the row; the last window's neighbour is the one above it.
    int order[3] = {0, 1, 2}, n = 0;

    if(l->views == 1) order[1] = 2;

    n = l->views + 1;

    int at = 0;

    while(order[at] != active) at++;

    int  other = at + 1 < n ? order[at + 1] : order[at - 1];
    int  least, most, other_least, other_most;
    int *mine = rows_of(l, active, &least, &most), *theirs = rows_of(l, other, &other_least, &other_most);

    if(*mine + rows < least || *mine + rows > most || *theirs - rows < other_least || *theirs - rows > other_most)
        return false;

    *mine += rows;
    *theirs -= rows;
    return true;
}