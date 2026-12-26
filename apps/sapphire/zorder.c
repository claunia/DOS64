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
 * @file zorder.c
 * @brief The flush cascade: which windows above a drawn one a flush covers (D253).
 */

#include "zorder.h"

int zorder_cascade(const zorder_window *windows, int count, int below, sap_rect flushed,
                   int *hits, bool *content_hit, int max)
{
    if(!windows || !hits || !content_hit || max <= 0 || count <= 0) return 0;

    if(below > count) below = count;

    int n = 0;

    for(int i = 0; i < below && n < max; i++)
    {
        if(!windows[i].visible) continue;

        sap_rect hit = sap_rect_intersect(flushed, windows[i].rect);

        if(hit.w <= 0 || hit.h <= 0) continue;

        sap_rect chit = sap_rect_intersect(flushed, windows[i].content);

        hits[n]        = i;
        content_hit[n] = windows[i].owned && chit.w > 0 && chit.h > 0;
        n++;
    }

    return n;
}
