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
 * @file icons.c
 * @brief MAXVIEW's icon sets: an application's icon and its documents' for each kind of program the ViewMAX User
 *        Guide's chapter 5 names, in MAXVIEW's own drawings.
 *
 * An application is a window with a black title bar, a document a page with its corner folded, as the generic ones;
 * each set draws its own sign in them, in a 16x12 box.
 */

#include <stdlib.h>

#include <sapphire/draw.h>

#include "icons.h"

const char *icons_name(int set)
{
    static const char *const names[ICONS_SETS] = {
        "Accounting",     "Communications", "Database",          "Draw",    "Desktop Publishing",
        "Education",      "Games",          "Generic",           "Graph",   "Multi-function",
        "Outline",        "Paint",          "Programmer's tool", "Project", "Spreadsheet",
        "Word Processor",
    };

    return set >= 0 && set < ICONS_SETS ? names[set] : names[ICONS_GENERIC];
}

/** A line from @p x0, @p y0 to @p x1, @p y1, in @p ink (a GFX_* index mapped through the surface's palette).
 *  Uses sap_draw_pixel directly; icons are small and always within bounds, so no clip check is needed. */
static void line(gfx_surface *g, int x0, int y0, int x1, int y1, uint8_t ink)
{
    sap_handle  *h = g->h;
    sap_surface *s = g->screen;
    sap_colour   c = g->palette[ink & 0x0F];
    int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;

    for(;;)
    {
        sap_draw_pixel(h, s, x0, y0, c);

        if(x0 == x1 && y0 == y1) break;

        int e2 = 2 * err;

        if(e2 >= dy)
        {
            err += dy;
            x0 += sx;
        }

        if(e2 <= dx)
        {
            err += dx;
            y0 += sy;
        }
    }
}

/** Set @p set's sign in the 16x12 box at @p x, @p y. */
static void sign(gfx_surface *g, int set, int x, int y, uint8_t ink, uint8_t paper)
{
    sap_handle  *sh = g->h;
    sap_surface *ss = g->screen;
    sap_colour   ci = g->palette[ink & 0x0F];
    sap_colour   cp = g->palette[paper & 0x0F];

#define F(a, b, w, h) sap_draw_fill(sh, ss, (sap_rect){x + (a), y + (b), (w), (h)}, ci)
#define R(a, b, w, h) sap_draw_frame(sh, ss, (sap_rect){x + (a), y + (b), (w), (h)}, 1, ci)
#define H(a, b, w)    sap_draw_hline(sh, ss, x + (a), y + (b), (w), ci)
#define V(a, b, h)    sap_draw_vline(sh, ss, x + (a), y + (b), (h), ci)
#define L(a, b, c, d) line(g, x + (a), y + (b), x + (c), y + (d), ink)

    switch(set)
    {
        case 0:  // Accounting: a dollar sign.
            V(7, 0, 12);
            F(4, 2, 8, 2);
            F(3, 3, 2, 3);
            F(4, 5, 8, 2);
            F(11, 6, 2, 3);
            F(4, 8, 8, 2);
            break;
        case 1:  // Communications: a telephone.
            F(2, 1, 12, 2);
            F(1, 2, 3, 3);
            F(12, 2, 3, 3);
            R(4, 5, 8, 7);
            F(6, 6, 4, 1);
            for(int i = 0; i < 3; i++) H(5 + 2 * i, 9, 1);
            break;
        case 2:  // Database: a card file's drawers.
            R(2, 0, 12, 6);
            R(2, 5, 12, 7);
            H(6, 2, 4);
            H(6, 8, 4);
            break;
        case 3:  // Draw: a set square and a pencil.
            V(1, 0, 12);
            H(1, 11, 10);
            L(1, 0, 10, 11);
            L(15, 1, 9, 7);
            L(14, 0, 8, 6);
            L(8, 6, 8, 8);
            break;
        case 4:  // Desktop Publishing: a page's columns and a picture.
            F(1, 0, 6, 5);
            for(int r = 0; r < 6; r++) H(9, 2 * r, 6);
            for(int r = 0; r < 3; r++) H(1, 7 + 2 * r, 6);
            break;
        case 5:  // Education: a mortarboard.
            L(0, 3, 7, 0);
            L(7, 0, 14, 3);
            L(14, 3, 7, 6);
            L(7, 6, 0, 3);
            R(4, 5, 7, 4);
            V(14, 3, 6);
            F(13, 9, 3, 2);
            break;
        case 6:  // Games: noughts and crosses.
            V(5, 0, 12);
            V(10, 0, 12);
            H(0, 4, 16);
            H(0, 8, 16);
            L(1, 0, 3, 2);
            L(3, 0, 1, 2);
            R(6, 5, 3, 2);
            L(12, 9, 14, 11);
            L(14, 9, 12, 11);
            break;
        case 8:  // Graph: bars on their axes.
            V(1, 0, 12);
            H(1, 11, 15);
            F(4, 6, 2, 5);
            F(8, 2, 2, 9);
            F(12, 4, 2, 7);
            break;
        case 9:  // Multi-function: a little of everything.
            R(0, 0, 7, 5);
            V(3, 0, 5);
            F(10, 2, 2, 3);
            F(13, 0, 2, 5);
            H(0, 8, 7);
            H(0, 10, 5);
            sap_draw_disc(sh, ss, x + 12, y + 9, 2, ci);
            break;
        case 10:  // Outline: headings and their points.
            F(1, 1, 2, 2);
            H(4, 2, 11);
            F(4, 5, 2, 2);
            H(7, 6, 8);
            F(4, 9, 2, 2);
            H(7, 10, 8);
            break;
        case 11:  // Paint: a brush.
            L(15, 0, 9, 6);
            L(14, 0, 8, 6);
            F(4, 6, 6, 3);
            L(4, 9, 2, 11);
            L(6, 9, 5, 11);
            L(8, 9, 8, 11);
            break;
        case 12:  // Programmer's tool: a hammer.
            F(2, 0, 12, 4);
            F(7, 4, 2, 8);
            break;
        case 13:  // Project: tasks and their links.
            R(0, 0, 5, 4);
            R(11, 0, 5, 4);
            R(5, 8, 6, 4);
            H(5, 2, 6);
            L(2, 4, 6, 8);
            L(13, 4, 9, 8);
            break;
        case 14:  // Spreadsheet: cells, their heading row shaded.
            R(0, 0, 16, 12);
            F(0, 0, 16, 3);
            V(5, 0, 12);
            V(10, 0, 12);
            H(0, 6, 16);
            H(0, 9, 16);
            sap_draw_hline(sh, ss, x + 6, y + 1, 3, cp);
            sap_draw_hline(sh, ss, x + 11, y + 1, 3, cp);
            break;
        case 15:  // Word Processor: a typewriter.
            R(4, 0, 8, 5);
            H(6, 2, 4);
            F(1, 5, 14, 3);
            for(int k = 0; k < 6; k++) H(2 + 2 * k, 9, 1);
            H(3, 11, 10);
            break;
        default:  // Generic: lines of text.
            H(-1, 3, 14);
            H(-1, 7, 18);
            break;
    }

#undef F
#undef R
#undef H
#undef V
#undef L
}

void icons_draw(gfx_surface *g, int set, bool document, int x, int y, bool inverted)
{
    sap_handle  *h = g->h;
    sap_surface *s = g->screen;
    uint8_t      ink   = inverted ? GFX_WHITE : GFX_BLACK;
    uint8_t      paper = inverted ? GFX_BLACK : GFX_WHITE;
    sap_colour   ci    = g->palette[ink & 0x0F];
    sap_colour   cp    = g->palette[paper & 0x0F];

    if(set < 0 || set >= ICONS_SETS) set = ICONS_GENERIC;

    if(!document)
    {
        // A program: a window, its title bar black.
        sap_draw_fill(h, s, (sap_rect){x + 3, y + 2, 26, 21}, cp);
        sap_draw_frame(h, s, (sap_rect){x + 3, y + 2, 26, 21}, 1, ci);
        sap_draw_fill(h, s, (sap_rect){x + 3, y + 2, 26, 5}, ci);
        sign(g, set, x + 8, y + 8, ink, paper);
        return;
    }

    // A page with its corner folded; the generic one is blank.
    sap_draw_fill(h, s, (sap_rect){x + 7, y + 1, 18, 22}, cp);
    sap_draw_hline(h, s, x + 7, y + 1, 12, ci);
    sap_draw_vline(h, s, x + 7, y + 1, 22, ci);
    sap_draw_hline(h, s, x + 7, y + 22, 18, ci);
    sap_draw_vline(h, s, x + 24, y + 7, 16, ci);

    for(int i = 0; i < 6; i++) sap_draw_pixel(h, s, x + 19 + i, y + 1 + i, ci);

    sap_draw_vline(h, s, x + 19, y + 1, 6, ci);
    sap_draw_hline(h, s, x + 19, y + 6, 6, ci);

    if(set != ICONS_GENERIC) sign(g, set, x + 8, y + 9, ink, paper);
}