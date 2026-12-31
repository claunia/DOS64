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
 * @file menu_save.c
 * @brief The background a pull-down menu is drawn over, when a repaint of the program has covered part of it (D527).
 *
 * Pure logic, with no screen or program in it, so the host unit tests run it directly.
 */

#include "menu_save.h"

void menu_save_keep_old(uint8_t *fresh, const uint8_t *old, int x, int y, int w, int h, int bpp, int kx, int ky,
                        int kw, int kh)
{
    if(!fresh || !old || w <= 0 || h <= 0 || bpp <= 0) return;

    for(int row = 0; row < h; row++)
        for(int col = 0; col < w; col++)
        {
            int dx = x + col, dy = y + row;
            int inside = dx >= kx && dx < kx + kw && dy >= ky && dy < ky + kh;

            if(inside) continue;

            size_t at = ((size_t)row * (size_t)w + (size_t)col) * (size_t)bpp;

            for(int b = 0; b < bpp; b++) fresh[at + (size_t)b] = old[at + (size_t)b];
        }
}
