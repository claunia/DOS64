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
 * @file sap_compat.c
 * @brief MAXVIEW's surface context: setup, teardown and present, over the Sapphire bindings (D402, D403).
 *
 * The drawing primitives have been converted to sap_draw_* calls at their call sites; what remains here is the
 * surface context (the Sapphire connection, screen surface and 16-colour palette) and its lifecycle. Events are in
 * event.c.
 */

#include <string.h>

#include <sapphire/sapphire.h>

#include "sap_compat.h"

/* ----- The palette: GFX_* index to Sapphire RGBA. GEM's 16 colours. */

static const sap_colour gem_palette[16] = {
    {0x00, 0x00, 0x00, 0xFF},  // GFX_BLACK
    {0x00, 0x00, 0xAA, 0xFF},  // GFX_BLUE
    {0x00, 0xAA, 0x00, 0xFF},  // GFX_GREEN
    {0x00, 0xAA, 0xAA, 0xFF},  // GFX_CYAN
    {0xAA, 0x00, 0x00, 0xFF},  // GFX_RED
    {0xAA, 0x00, 0xAA, 0xFF},  // GFX_MAGENTA
    {0xAA, 0x55, 0x00, 0xFF},  // GFX_BROWN
    {0xAA, 0xAA, 0xAA, 0xFF},  // GFX_LIGHT_GRAY
    {0x55, 0x55, 0x55, 0xFF},  // GFX_DARK_GRAY
    {0x55, 0x55, 0xFF, 0xFF},  // GFX_LIGHT_BLUE
    {0x55, 0xFF, 0x55, 0xFF},  // GFX_LIGHT_GREEN
    {0x55, 0xFF, 0xFF, 0xFF},  // GFX_LIGHT_CYAN
    {0xFF, 0x55, 0x55, 0xFF},  // GFX_LIGHT_RED
    {0xFF, 0x55, 0xFF, 0xFF},  // GFX_LIGHT_MAGENTA
    {0xFF, 0xFF, 0x55, 0xFF},  // GFX_YELLOW
    {0xFF, 0xFF, 0xFF, 0xFF},  // GFX_WHITE
};

bool gfx_open(gfx_surface *s, sap_handle *h, int width, int height)
{
    memset(s, 0, sizeof(*s));

    s->h      = h;
    s->screen = sap_draw_screen(h);

    if(!s->screen) return false;

    s->width  = width;
    s->height = height;
    s->clip   = (gfx_rect){0, 0, width, height};

    memcpy(s->palette, gem_palette, sizeof(gem_palette));

    return true;
}

void gfx_close(gfx_surface *s) { (void)s; }

void gfx_present(gfx_surface *s, gfx_rect r)
{
    if(r.w <= 0 || r.h <= 0) return;
    sap_draw_flush(s->h, (sap_rect){r.x, r.y, r.w, r.h});
}
