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
 * @file bitmap.c
 * @brief The bitmaps a program holds in the host (D344, D402, D460): making, freeing and drawing them, and the
 *        copy between two surfaces.
 */

#include "bitmap.h"

#include <stdlib.h>
#include <string.h>

/** Whether @p w by @p h is a size a bitmap has. */
static bool size_fits(int w, int h) { return w > 0 && h > 0 && w <= HOST_BITMAP_MAX && h <= HOST_BITMAP_MAX; }

/** The display pixels a Sapphire pixel of @p s covers, a side. */
static int scale_of(const sap_surface *s) { return s->scale > 1 ? s->scale : 1; }

/** The bytes a display pixel of @p s takes. */
static int pixel_bytes(const sap_surface *s) { return s->format == SAP_PIXEL_RGBA ? 4 : 1; }

/** The rectangle of the whole of @p s, in Sapphire pixels. */
static sap_rect bounds_of(const sap_surface *s)
{
    return (sap_rect){0, 0, s->width / scale_of(s), s->height / scale_of(s)};
}

host_bitmap *host_bitmap_colour(int w, int h, uint8_t *rgba)
{
    host_bitmap *b = rgba && size_fits(w, h) ? calloc(1, sizeof(*b)) : NULL;

    if(!b)
    {
        free(rgba);
        return NULL;
    }

    b->kind = HOST_BITMAP_COLOUR;
    b->w    = w;
    b->h    = h;
    b->rgba = rgba;

    return b;
}

host_bitmap *host_bitmap_mono(int w, int h, const uint8_t *mask, const uint8_t *image)
{
    if(!image || !size_fits(w, h)) return NULL;

    size_t       plane = (size_t)((w + 7) / 8) * (size_t)h;
    host_bitmap *b     = calloc(1, sizeof(*b));
    uint8_t     *bits  = malloc(plane * 2);

    if(!b || !bits)
    {
        free(b);
        free(bits);
        return NULL;
    }

    /* Without a mask every pixel is drawn. */
    if(mask) memcpy(bits, mask, plane);
    else memset(bits, 0xFF, plane);

    memcpy(bits + plane, image, plane);

    b->kind  = HOST_BITMAP_MONO;
    b->w     = w;
    b->h     = h;
    b->mask  = bits;
    b->image = bits + plane;

    return b;
}

host_bitmap *host_bitmap_offscreen(int w, int h, const sap_surface *like)
{
    if(!like || !size_fits(w, h)) return NULL;

    int          scale = scale_of(like);
    host_bitmap *b     = calloc(1, sizeof(*b));

    if(!b) return NULL;

    b->surface = sap_surface_new(w * scale, h * scale, like->format);

    if(!b->surface)
    {
        free(b);
        return NULL;
    }

    b->surface->palette     = like->palette;
    b->surface->red_shift   = like->red_shift;
    b->surface->green_shift = like->green_shift;
    b->surface->blue_shift  = like->blue_shift;
    sap_surface_set_scale(b->surface, scale);

    b->kind = HOST_BITMAP_OFFSCREEN;
    b->w    = w;
    b->h    = h;

    /* Black, whatever the format: the pixels sap_surface_new() gives are zero, which is no colour of a palette
     * in particular. */
    sap_draw_fill(b->surface, (sap_rect){0, 0, w, h}, SAP_BLACK);

    return b;
}

void host_bitmap_free(host_bitmap *b)
{
    if(!b) return;

    free(b->rgba);
    free(b->mask);  /* The image is in the mask's allocation. */
    sap_surface_free(b->surface);
    free(b);
}

void host_bitmap_draw(sap_surface *to, const host_bitmap *b, int x, int y, sap_colour foreground,
                      sap_colour background)
{
    if(!to || !b) return;

    switch(b->kind)
    {
        case HOST_BITMAP_COLOUR:
        {
            /* Only the pixels in the clip are walked. */
            sap_rect in = sap_rect_intersect((sap_rect){x, y, b->w, b->h}, to->clip);

            for(int py = in.y; py < in.y + in.h; py++)
                for(int px = in.x; px < in.x + in.w; px++)
                {
                    const uint8_t *c = &b->rgba[((size_t)(py - y) * (size_t)b->w + (size_t)(px - x)) * 4];

                    if(c[3]) sap_draw_pixel(to, px, py, (sap_colour){c[0], c[1], c[2], c[3]});
                }
            break;
        }

        case HOST_BITMAP_MONO:
        {
            sap_bitmap bits = {b->w, b->h, b->mask, b->image};

            sap_draw_bitmap(to, &bits, x, y, foreground, background);
            break;
        }

        case HOST_BITMAP_OFFSCREEN:
            host_surface_copy(to, x, y, b->surface, (sap_rect){0, 0, b->w, b->h});
            break;
    }
}

void host_surface_copy(sap_surface *to, int x, int y, const sap_surface *from, sap_rect r)
{
    if(!to || !from) return;

    /* What of the source there is, and where that lands. */
    sap_rect src = sap_rect_intersect(r, bounds_of(from));

    if(src.w <= 0 || src.h <= 0) return;

    x += src.x - r.x;
    y += src.y - r.y;

    /* What of that the destination shows. */
    sap_rect dst = sap_rect_intersect(sap_rect_intersect((sap_rect){x, y, src.w, src.h}, to->clip), bounds_of(to));

    if(dst.w <= 0 || dst.h <= 0) return;

    src.x += dst.x - x;
    src.y += dst.y - y;

    if(to->format != from->format || scale_of(to) != scale_of(from))
    {
        /* Not the same pixels: colour by colour, through the library. Never the same surface, so no overlap. */
        sap_rect clip = to->clip;

        sap_surface_clip(to, dst);
        sap_draw_blit(to, dst.x, dst.y, from, (sap_rect){src.x, src.y, dst.w, dst.h});
        to->clip = clip;
        return;
    }

    /* The same pixels: display rows as they are, in the order that does not overwrite those still to copy. */
    int    scale = scale_of(to), bpp = pixel_bytes(to);
    int    rows  = dst.h * scale;
    size_t bytes = (size_t)dst.w * (size_t)scale * (size_t)bpp;

    for(int i = 0; i < rows; i++)
    {
        int row = dst.y > src.y ? rows - 1 - i : i;

        memmove((uint8_t *)to->pixels + (size_t)(dst.y * scale + row) * (size_t)to->pitch
                    + (size_t)(dst.x * scale) * (size_t)bpp,
                (const uint8_t *)from->pixels + (size_t)(src.y * scale + row) * (size_t)from->pitch
                    + (size_t)(src.x * scale) * (size_t)bpp,
                bytes);
    }
}

sap_colour host_surface_pixel(const sap_surface *s, int x, int y)
{
    sap_colour c = {0, 0, 0, 0xFF};

    if(!s || !sap_rect_contains(bounds_of(s), x, y)) return c;

    /* The top left display pixel of the Sapphire pixel's block (D269). */
    const uint8_t *at = (const uint8_t *)s->pixels + (size_t)(y * scale_of(s)) * (size_t)s->pitch
                        + (size_t)(x * scale_of(s)) * (size_t)pixel_bytes(s);

    if(s->format == SAP_PIXEL_RGBA)
    {
        uint32_t px;

        memcpy(&px, at, sizeof(px));
        c.r = (uint8_t)(px >> s->red_shift);
        c.g = (uint8_t)(px >> s->green_shift);
        c.b = (uint8_t)(px >> s->blue_shift);
    }
    else if(s->palette)
    {
        c   = s->palette[*at];
        c.a = 0xFF;
    }
    else
        c.r = c.g = c.b = (uint8_t)(*at << 4);

    return c;
}