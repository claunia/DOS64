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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file svg.c
 * @brief SVG rendering for Sapphire icons, through nanosvg (D344).
 *
 * nanosvg (zlib licence, third_party/nanosvg) parses SVG data and rasterizes it
 * into an RGBA pixel buffer, which is then drawn on the surface.
 */

#include <stdlib.h>
#include <string.h>

#include "sap_draw.h"

#define NANOSVG_IMPLEMENTATION
#include "nanosvg.h"
#define NANOSVGRAST_IMPLEMENTATION
#include "nanosvgrast.h"

/**
 * Renders SVG data onto a surface at (@p x, @p y), scaled to @p width by @p height
 * Sapphire pixels. Returns false when the SVG cannot be parsed.
 */
bool sap_svg_draw(sap_surface *s, const char *svg_data, size_t svg_size,
                  int x, int y, int width, int height)
{
    if(!s || !svg_data || svg_size == 0 || width <= 0 || height <= 0)
        return false;

    /* nanosvg needs a null-terminated string; copy the data. */
    char *svg_copy = malloc(svg_size + 1);
    if(!svg_copy) return false;
    memcpy(svg_copy, svg_data, svg_size);
    svg_copy[svg_size] = '\0';

    NSVGimage *image = nsvgParse(svg_copy, "px", 96.0f);
    free(svg_copy);

    if(!image) return false;

    NSVGrasterizer *rast = nsvgCreateRasterizer();
    if(!rast)
    {
        nsvgDelete(image);
        return false;
    }

    /* Allocate the RGBA pixel buffer. */
    unsigned char *pixels = malloc((size_t)width * height * 4);
    if(!pixels)
    {
        nsvgDeleteRasterizer(rast);
        nsvgDelete(image);
        return false;
    }
    memset(pixels, 0, (size_t)width * height * 4);

    /* Calculate the scale to fit the SVG into the target size. */
    float scale_x = (float)width / image->width;
    float scale_y = (float)height / image->height;
    float scale = scale_x < scale_y ? scale_x : scale_y;

    nsvgRasterize(rast, image, 0, 0, scale, pixels, width, height, width * 4);

    /* Draw the pixels onto the surface, respecting the clip rectangle. */
    int sap_scale = s->scale > 1 ? s->scale : 1;

    for(int py = 0; py < height; py++)
    {
        for(int px = 0; px < width; px++)
        {
            const unsigned char *p = &pixels[((size_t)py * width + px) * 4];
            uint8_t a = p[3];

            if(a == 0) continue;  /* Fully transparent. */

            sap_colour c = {p[0], p[1], p[2], a};

            /* Scale to display pixels if needed. */
            if(sap_scale > 1)
            {
                for(int dy = 0; dy < sap_scale; dy++)
                    for(int dx = 0; dx < sap_scale; dx++)
                        sap_draw_pixel(s, x + px * sap_scale + dx, y + py * sap_scale + dy, c);
            }
            else
                sap_draw_pixel(s, x + px, y + py, c);
        }
    }

    free(pixels);
    nsvgDeleteRasterizer(rast);
    nsvgDelete(image);

    return true;
}
