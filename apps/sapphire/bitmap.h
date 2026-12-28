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
 * @file bitmap.h
 * @brief The bitmaps a program holds in the host (D344, D402, D460): a picture in colour decoded from its
 *        resources, a picture of one colour it uploaded, and a bitmap off the screen it draws into. Pure, so the
 *        host unit tests can check it.
 */

#ifndef SAPPHIRE_HOST_BITMAP_H
#define SAPPHIRE_HOST_BITMAP_H

#include <stdint.h>

#include "sap_draw.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** What a bitmap holds. */
    typedef enum
    {
        HOST_BITMAP_COLOUR,   ///< Pixels in colour with alpha, as the resource handlers decode them (D344).
        HOST_BITMAP_MONO,     ///< A mask and an image of a bit a pixel, drawn in the colours given (D402).
        HOST_BITMAP_OFFSCREEN ///< A surface off the screen, in the screen's format, that is drawn into (D460).
    } host_bitmap_kind;

    /** A bitmap of a program; the handle the program has is its address. */
    typedef struct host_bitmap
    {
        host_bitmap_kind kind;
        int              w, h;     ///< In Sapphire pixels.
        uint8_t         *rgba;     ///< HOST_BITMAP_COLOUR: w * h * 4 bytes, R, G, B, A a pixel.
        uint8_t         *mask;     ///< HOST_BITMAP_MONO: a row starting at a byte, its left pixel in bit 7.
        uint8_t         *image;    ///< HOST_BITMAP_MONO: as the mask; in the mask's allocation.
        sap_surface     *surface;  ///< HOST_BITMAP_OFFSCREEN: what is drawn on.
        struct host_bitmap *next;  ///< The program's list of them, which the host keeps.
    } host_bitmap;

    /** The widest and the tallest bitmap made, in Sapphire pixels. */
    #define HOST_BITMAP_MAX 16384

    /** Makes a bitmap in colour of @p rgba, @p w * @p h * 4 bytes from malloc(), which the bitmap takes over and
     *  frees, also when it returns NULL: without memory, or for a size that is not one. */
    host_bitmap *host_bitmap_colour(int w, int h, uint8_t *rgba);

    /** Makes a bitmap of one colour, copying @p mask and @p image: @p w by @p h pixels, a bit a pixel, a row
     *  starting at a byte and its left pixel in bit 7. A NULL @p mask draws every pixel. Returns NULL without
     *  memory, without an image, or for a size that is not one. */
    host_bitmap *host_bitmap_mono(int w, int h, const uint8_t *mask, const uint8_t *image);

    /** Makes a bitmap off the screen of @p w by @p h Sapphire pixels, black, in the format, the palette and the
     *  scale of @p like, the screen, so that what is drawn in it is what would be drawn on the screen. Returns
     *  NULL without memory, or for a size that is not one. */
    host_bitmap *host_bitmap_offscreen(int w, int h, const sap_surface *like);

    /** Frees a bitmap and what it holds. */
    void host_bitmap_free(host_bitmap *b);

    /** Draws @p b with its top left at @p x, @p y of @p to, clipped to its clip. A bitmap in colour is blended
     *  by its alpha and one off the screen is copied as it is; the pixels of a bitmap of one colour take
     *  @p foreground where its image is set and @p background elsewhere in its mask, or nothing where
     *  @p background has no alpha. */
    void host_bitmap_draw(sap_surface *to, const host_bitmap *b, int x, int y, sap_colour foreground,
                          sap_colour background);

    /** Copies the rectangle @p r of @p from to @p x, @p y of @p to, in Sapphire pixels, clipped to @p from and to
     *  the clip of @p to. The two may be the same surface and the rectangles may overlap. Surfaces of the same
     *  format and scale are copied display pixel by display pixel. */
    void host_surface_copy(sap_surface *to, int x, int y, const sap_surface *from, sap_rect r);

    /** The colour of the Sapphire pixel at @p x, @p y of @p s: black outside it. */
    sap_colour host_surface_pixel(const sap_surface *s, int x, int y);

#ifdef __cplusplus
}
#endif

#endif  // SAPPHIRE_HOST_BITMAP_H