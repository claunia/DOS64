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
 * @brief Icon rendering for Sapphire: SVG through nanosvg, PNG through stb_image (D344).
 *
 * nanosvg (zlib licence, third_party/nanosvg) parses SVG data and rasterizes it.
 * stb_image (public domain, third_party/stb) decodes PNG data.
 * Both produce an RGBA pixel buffer which is drawn on the surface or handed to the host's resource handlers.
 *
 * SVG data is validated before parsing: size limits prevent memory exhaustion,
 * and dangerous content (scripts, external references) is refused (D344).
 */

#include <stdlib.h>
#include <string.h>

#include "svg.h"

#define NANOSVG_IMPLEMENTATION
#include "nanosvg.h"
#define NANOSVGRAST_IMPLEMENTATION
#include "nanosvgrast.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_NO_JPEG
#define STBI_NO_BMP
#define STBI_NO_PSD
#define STBI_NO_TGA
#define STBI_NO_GIF
#define STBI_NO_HDR
#define STBI_NO_PIC
#define STBI_NO_PNM
#include "stb_image.h"

/* ----- Limits (D344): refuse icons that could exhaust memory or hang the parser. */

#define SVG_MAX_SIZE      (64 * 1024)  ///< SVG data bytes; icons are small.
#define SVG_MAX_DIMENSION 4096         ///< SVG width/height after parsing.
#define PNG_MAX_SIZE      (256 * 1024) ///< PNG data bytes.
#define PNG_MAX_DIMENSION 1024         ///< PNG width/height after decoding.
#define ICON_MAX_PIXELS   (256 * 256)  ///< Target render size in pixels.

/* ----- SVG validation (D344). */

/**
 * Checks SVG data before it is parsed: size limit, null bytes, and dangerous
 * content (scripts, external entity references, event handlers). Returns true
 * when the data is safe to render.
 */
bool sap_svg_validate(const char *data, size_t size)
{
    if(!data || size == 0 || size > SVG_MAX_SIZE) return false;

    /* Refuse null bytes: nanosvg expects a C string and would truncate. */
    for(size_t i = 0; i < size; i++)
        if(data[i] == '\0') return false;

    /* Refuse dangerous content. Case-insensitive search for script and
     * external reference elements, and event handler attributes. */
    static const char *const dangerous[] = {
        "<script", "<SCRIPT", "<Script",
        "javascript:", "JAVASCRIPT:", "JavaScript:",
        "<!ENTITY", "<!entity", "<!Doctype", "<!DOCTYPE",
        "xlink:href=\"http", "XLINK:HREF=\"HTTP",
        "href=\"http", "HREF=\"HTTP",
        "onload=", "ONLOAD=", "onclick=", "ONCLICK=",
        "onerror=", "ONERROR=", "onbegin=", "ONBEGIN=",
        "<?xml-stylesheet", "<?XML-STYLESHEET",
        NULL
    };

    for(int i = 0; dangerous[i]; i++)
    {
        size_t len = strlen(dangerous[i]);
        if(len > size) continue;

        for(size_t j = 0; j + len <= size; j++)
            if(memcmp(data + j, dangerous[i], len) == 0) return false;
    }

    return true;
}

/* ----- Shared pixel drawing. */

/** Draws an RGBA pixel buffer onto the surface at (@p x, @p y), in Sapphire pixels. */
static void draw_rgba(sap_surface *s, const unsigned char *pixels, int width, int height, int x, int y)
{
    for(int py = 0; py < height; py++)
    {
        for(int px = 0; px < width; px++)
        {
            const unsigned char *p = &pixels[((size_t)py * width + px) * 4];
            if(p[3] == 0) continue;

            sap_colour c = {p[0], p[1], p[2], p[3]};
            sap_draw_pixel(s, x + px, y + py, c);
        }
    }
}

/* ----- SVG rendering. */

bool sap_svg_rasterize(const char *svg_data, size_t svg_size, int width, int height, unsigned char **rgba_out)
{
    if(rgba_out) *rgba_out = NULL;
    if(!rgba_out || width <= 0 || height <= 0) return false;
    if((size_t)(width * height) > ICON_MAX_PIXELS) return false;

    /* Validates before parsing (D344). */
    if(!sap_svg_validate(svg_data, svg_size)) return false;

    char *svg_copy = malloc(svg_size + 1);
    if(!svg_copy) return false;
    memcpy(svg_copy, svg_data, svg_size);
    svg_copy[svg_size] = '\0';

    NSVGimage *image = nsvgParse(svg_copy, "px", 96.0f);
    free(svg_copy);

    if(!image) return false;

    /* Refuse unreasonably large SVG dimensions. */
    if(image->width > SVG_MAX_DIMENSION || image->height > SVG_MAX_DIMENSION ||
       image->width <= 0 || image->height <= 0)
    {
        nsvgDelete(image);
        return false;
    }

    NSVGrasterizer *rast = nsvgCreateRasterizer();
    if(!rast)
    {
        nsvgDelete(image);
        return false;
    }

    unsigned char *pixels = malloc((size_t)width * height * 4);
    if(!pixels)
    {
        nsvgDeleteRasterizer(rast);
        nsvgDelete(image);
        return false;
    }
    memset(pixels, 0, (size_t)width * height * 4);

    float scale_x = (float)width / image->width;
    float scale_y = (float)height / image->height;
    float scale = scale_x < scale_y ? scale_x : scale_y;

    nsvgRasterize(rast, image, 0, 0, scale, pixels, width, height, width * 4);

    nsvgDeleteRasterizer(rast);
    nsvgDelete(image);

    *rgba_out = pixels;
    return true;
}

bool sap_svg_draw(sap_surface *s, const char *svg_data, size_t svg_size,
                  int x, int y, int width, int height)
{
    if(!s) return false;

    unsigned char *pixels = NULL;

    if(!sap_svg_rasterize(svg_data, svg_size, width, height, &pixels)) return false;

    draw_rgba(s, pixels, width, height, x, y);

    free(pixels);
    return true;
}

/* ----- PNG rendering. */

bool sap_png_decode(const unsigned char *png_data, size_t png_size, int width, int height,
                    unsigned char **rgba_out, int *out_width, int *out_height)
{
    if(rgba_out) *rgba_out = NULL;
    if(!rgba_out || !png_data || png_size == 0 || png_size > PNG_MAX_SIZE) return false;
    if((width <= 0) != (height <= 0)) return false;  /* Both or neither. */
    if(width > 0 && (size_t)(width * height) > ICON_MAX_PIXELS) return false;

    int pw, ph, channels;
    unsigned char *rgba = stbi_load_from_memory(png_data, (int)png_size, &pw, &ph, &channels, 4);

    if(!rgba) return false;

    /* Refuse unreasonably large PNGs. */
    if(pw <= 0 || ph <= 0 || pw > PNG_MAX_DIMENSION || ph > PNG_MAX_DIMENSION)
    {
        stbi_image_free(rgba);
        return false;
    }

    int tw = width > 0 ? width : pw;
    int th = height > 0 ? height : ph;

    unsigned char *out = malloc((size_t)tw * th * 4);

    if(!out)
    {
        stbi_image_free(rgba);
        return false;
    }

    if(pw == tw && ph == th)
    {
        /* Exact size: copy as it is. */
        memcpy(out, rgba, (size_t)tw * th * 4);
    }
    else
    {
        /* Scale with bilinear interpolation. */
        for(int dy = 0; dy < th; dy++)
        {
            /* Source Y coordinate, as a fixed-point value. */
            int sy = (int)((int64_t)dy * ph * 256 / th);
            int y0 = sy >> 8;
            int y1 = y0 + 1 < ph ? y0 + 1 : ph - 1;
            int fy = sy & 0xFF;

            for(int dx = 0; dx < tw; dx++)
            {
                int sx = (int)((int64_t)dx * pw * 256 / tw);
                int x0 = sx >> 8;
                int x1 = x0 + 1 < pw ? x0 + 1 : pw - 1;
                int fx = sx & 0xFF;

                const unsigned char *p00 = &rgba[((size_t)y0 * pw + x0) * 4];
                const unsigned char *p01 = &rgba[((size_t)y0 * pw + x1) * 4];
                const unsigned char *p10 = &rgba[((size_t)y1 * pw + x0) * 4];
                const unsigned char *p11 = &rgba[((size_t)y1 * pw + x1) * 4];

                unsigned char *o = &out[((size_t)dy * tw + dx) * 4];

                for(int c = 0; c < 4; c++)
                {
                    /* Bilinear: top = p00 + (p01 - p00) * fx/256, etc. */
                    int top    = p00[c] + ((p01[c] - p00[c]) * fx >> 8);
                    int bottom = p10[c] + ((p11[c] - p10[c]) * fx >> 8);
                    o[c] = (unsigned char)(top + ((bottom - top) * fy >> 8));
                }
            }
        }
    }

    stbi_image_free(rgba);

    *rgba_out = out;
    if(out_width) *out_width = tw;
    if(out_height) *out_height = th;
    return true;
}

/**
 * Renders PNG data onto a surface at (@p x, @p y). When the PNG's size differs
 * from @p width by @p height, it is scaled with bilinear interpolation.
 * Returns false when the PNG cannot be decoded.
 */
bool sap_png_draw(sap_surface *s, const unsigned char *png_data, size_t png_size,
                  int x, int y, int width, int height)
{
    if(!s || width <= 0 || height <= 0) return false;

    unsigned char *pixels = NULL;
    int           w = 0, h = 0;

    if(!sap_png_decode(png_data, png_size, width, height, &pixels, &w, &h)) return false;

    draw_rgba(s, pixels, w, h, x, y);

    free(pixels);
    return true;
}
