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
 * @file sap_compat.h
 * @brief MAXVIEW's surface context: the Sapphire connection, screen surface and 16-colour palette (D402, D403).
 *
 * MAXVIEW was written to draw directly on a mapped VGA surface, a byte a pixel. As a Sapphire .APP it cannot: the
 * host owns the screen, and every drawing call goes to it over a pipe. Drawing now goes through sap_draw_* calls
 * at the call sites; this header keeps the surface context those calls read (the connection, the screen surface
 * and the palette that maps MAXVIEW's 16 colour indices to Sapphire's RGBA), and the font descriptor.
 */

#ifndef MAXVIEW_SAP_COMPAT_H
#define MAXVIEW_SAP_COMPAT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <sapphire/sapphire.h>

#define SCREEN_WIDTH  640
#define SCREEN_HEIGHT 480

#ifdef __cplusplus
extern "C"
{
#endif

    /** VGA's 16 colours, as its default palette has them. */
    enum
    {
        GFX_BLACK,
        GFX_BLUE,
        GFX_GREEN,
        GFX_CYAN,
        GFX_RED,
        GFX_MAGENTA,
        GFX_BROWN,
        GFX_LIGHT_GRAY,
        GFX_DARK_GRAY,
        GFX_LIGHT_BLUE,
        GFX_LIGHT_GREEN,
        GFX_LIGHT_CYAN,
        GFX_LIGHT_RED,
        GFX_LIGHT_MAGENTA,
        GFX_YELLOW,
        GFX_WHITE
    };

    /* gfx_rect is layout-identical to sap_rect; the alias lets sap_rect_* functions take gfx_rect values directly. */
    typedef sap_rect gfx_rect;

    /** A font of 8-pixel wide characters, 256 of them, each @c height bytes, a row a byte, its left pixel bit 7. */
    typedef struct
    {
        int            height;
        const uint8_t *glyphs;
        sap_font      *handle;  ///< The host's font, once uploaded; NULL before.
    } gfx_font;

    /** What is drawn on: the Sapphire screen surface, and the palette colours map through. */
    typedef struct
    {
        sap_handle  *h;       ///< The Sapphire connection.
        sap_surface *screen;  ///< The host's screen surface.
        sap_colour   palette[16];  ///< GFX_* index to RGBA.
        int          width, height;
        gfx_rect     clip;
    } gfx_surface;

    /** Connects to the host and sets up the screen surface and palette. False when the host is not there. */
    bool gfx_open(gfx_surface *s, sap_handle *h, int width, int height);

    /** Disconnects from the host. */
    void gfx_close(gfx_surface *s);

    /** Shows what was drawn in @p r now. */
    void gfx_present(gfx_surface *s, gfx_rect r);

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_SAP_COMPAT_H
