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
 * @file grid.c
 * @brief Where a MAXVIEW window puts its items: icons in rows of cells, or text a line each, and which is under a
 * point.
 */

#include "grid.h"

grid grid_make(sap_rect area, bool text)
{
    if(!text) return grid_make_icons(area, GRID_ICON_W);

    grid g = {area, area.w, GRID_TEXT_H, 1, 0};

    g.rows = area.h / g.cell_h;

    if(g.rows < 1) g.rows = 1;

    return g;
}

grid grid_make_icons(sap_rect area, int cell_w)
{
    grid g = {area, cell_w, GRID_ICON_H, 1, 0};

    g.columns = area.w / cell_w;

    if(g.columns < 1) g.columns = 1;

    // The cells share what is left over.
    g.cell_w = area.w / g.columns;

    g.rows = area.h / g.cell_h;

    if(g.rows < 1) g.rows = 1;

    return g;
}

int grid_total_rows(const grid *g, int count) { return (count + g->columns - 1) / g->columns; }

sap_rect grid_cell(const grid *g, int index, int top)
{
    int row = index / g->columns - top, column = index % g->columns;

    return (sap_rect){g->area.x + column * g->cell_w, g->area.y + row * g->cell_h, g->cell_w, g->cell_h};
}

int grid_at(const grid *g, int top, int count, int x, int y)
{
    if(!sap_rect_contains(g->area, x, y)) return -1;

    int column = (x - g->area.x) / g->cell_w, row = (y - g->area.y) / g->cell_h + top;
    int index = row * g->columns + column;

    return column < g->columns && index < count ? index : -1;
}

int grid_scroll_to(const grid *g, int top, int index)
{
    int row = index / g->columns;

    if(row < top) return row;
    if(row >= top + g->rows) return row - g->rows + 1;

    return top;
}