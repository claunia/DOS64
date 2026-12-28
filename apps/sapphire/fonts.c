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
 * @file fonts.c
 * @brief The fonts a program holds in the host (D463): making them of uploaded cells or of a font file's
 *        bytes, finding a font file, and rasterizing a text into a buffer.
 */

#include "fonts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** The subdirectory of the Sapphire directory every font lives in (D444). */
#define FONTS_SUBDIR "FONTS"

/** The widest and the tallest buffer a text is rasterized into, in pixels. */
#define RENDER_MAX 16384

host_font *host_font_cells(int height, const uint8_t *glyphs)
{
    if(!glyphs || height < 1 || height > 64) return NULL;

    size_t     bytes = 256 * (size_t)height;
    host_font *f     = calloc(1, sizeof(*f));
    uint8_t   *copy  = malloc(bytes);

    if(!f || !copy)
    {
        free(f);
        free(copy);
        return NULL;
    }

    memcpy(copy, glyphs, bytes);

    f->data          = copy;
    f->bitmap.height = height;
    f->bitmap.glyphs = copy;
    f->font          = (sap_font){SAP_FONT_BITMAP, height, &f->bitmap, NULL};

    return f;
}

host_font *host_font_from_file(uint8_t *data, size_t size, int em, float default_em)
{
    host_font *f = data && size ? calloc(1, sizeof(*f)) : NULL;

    if(!f)
    {
        free(data);
        return NULL;
    }

    f->data = data;

    if(sap_bitmap_font_load(&f->bitmap, data, size))
    {
        /* A bitmap font has one size, its file's. */
        f->font = (sap_font){SAP_FONT_BITMAP, f->bitmap.height, &f->bitmap, NULL};
        return f;
    }

    float pixels = em > 0 ? (float)em : default_em;

    if(pixels < HOST_FONT_EM_MIN) pixels = HOST_FONT_EM_MIN;
    if(pixels > HOST_FONT_EM_MAX) pixels = HOST_FONT_EM_MAX;

    f->ttf = sap_ttf_init(data, size, pixels);

    if(!f->ttf)
    {
        host_font_destroy(f);
        return NULL;
    }

    f->font = (sap_font){SAP_FONT_TRUETYPE, sap_ttf_line_height(f->ttf), NULL, f->ttf};

    return f;
}

void host_font_destroy(host_font *f)
{
    if(!f) return;

    if(f->ttf) sap_ttf_free(f->ttf);  /* Before the bytes it rasterizes from. */

    free(f->data);
    free(f);
}

bool host_font_path(const char *sapphire_dir, const char *path, char *out, size_t size)
{
    if(!out || !size) return false;

    out[0] = 0;

    if(!path || !*path) return false;

    /* A bare file name has no directory and no drive. */
    bool bare = !strchr(path, '\\') && !strchr(path, '/') && !strchr(path, ':');
    int  n;

    if(bare && sapphire_dir && *sapphire_dir)
    {
        size_t dir = strlen(sapphire_dir);

        n = snprintf(out, size, "%s%s" FONTS_SUBDIR "\\%s", sapphire_dir, sapphire_dir[dir - 1] == '\\' ? "" : "\\",
                     path);
    }
    else
        n = snprintf(out, size, "%s", path);

    if(n < 0 || (size_t)n >= size)
    {
        out[0] = 0;
        return false;
    }

    return true;
}

bool host_text_render(const sap_font *font, const char *text, size_t length, const sap_text_attr *attr,
                      uint8_t *coverage, int width, int height)
{
    if(!font || !coverage || width < 1 || height < 1 || width > RENDER_MAX || height > RENDER_MAX) return false;

    /* A surface of Sapphire's pixels, with no ink in it: white ink without a background leaves in each pixel's
     * red how much of it is ink, all of it from a bitmap font and a TrueType glyph's coverage at its edges. */
    sap_surface *s = sap_surface_new(width, height, SAP_PIXEL_RGBA);

    if(!s) return false;

    if(text && length)
        sap_draw_text_ex(s, font, 0, 0, text, length, (sap_colour){0xFF, 0xFF, 0xFF, 0xFF}, (sap_colour){0, 0, 0, 0},
                         attr);

    for(int y = 0; y < height; y++)
    {
        const uint8_t *row = (const uint8_t *)s->pixels + (size_t)y * (size_t)s->pitch;

        for(int x = 0; x < width; x++) coverage[(size_t)y * (size_t)width + (size_t)x] = row[(size_t)x * 4];
    }

    sap_surface_free(s);

    return true;
}