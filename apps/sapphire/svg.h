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
 * @file svg.h
 * @brief Icon rendering for Sapphire: SVG through nanosvg, PNG through stb_image (D344), declared for the host.
 *
 * The decoders produce an RGBA pixel buffer the caller frees with free(); the draw functions render one on a
 * surface. SVG data is validated before parsing (D344).
 */

#ifndef DOS64_SAPPHIRE_SVG_H
#define DOS64_SAPPHIRE_SVG_H

#include <stdbool.h>
#include <stddef.h>

#include "sap_draw.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** Checks SVG data before it is parsed: size limit, null bytes, and dangerous content (scripts, external
     *  references, event handlers). Returns true when the data is safe to render (D344). */
    bool sap_svg_validate(const char *data, size_t size);

    /** Rasterizes SVG data at @p width by @p height pixels into a new RGBA buffer in @p rgba_out, which the caller
     *  frees with free(). Returns false when the SVG is refused or cannot be parsed (D344). */
    bool sap_svg_rasterize(const char *svg_data, size_t svg_size, int width, int height, unsigned char **rgba_out);

    /** Decodes PNG data into a new RGBA buffer in @p rgba_out, which the caller frees with free(). When @p width
     *  and @p height are both positive the picture is scaled to them with bilinear interpolation and they go to
     *  @p out_width and @p out_height; when both are 0 the PNG's own size is used and returned there. Returns
     *  false when the PNG cannot be decoded or is refused (D344). */
    bool sap_png_decode(const unsigned char *png_data, size_t png_size, int width, int height,
                        unsigned char **rgba_out, int *out_width, int *out_height);

    /** Renders SVG data on @p s at (@p x, @p y), scaled to @p width by @p height Sapphire pixels (D344).
     *  Returns false when the SVG is refused or cannot be parsed. */
    bool sap_svg_draw(sap_surface *s, const char *svg_data, size_t svg_size,
                      int x, int y, int width, int height);

    /** Renders PNG data on @p s at (@p x, @p y), scaled to @p width by @p height Sapphire pixels with bilinear
     *  interpolation when the sizes differ (D344). Returns false when the PNG cannot be decoded. */
    bool sap_png_draw(sap_surface *s, const unsigned char *png_data, size_t png_size,
                      int x, int y, int width, int height);

#ifdef __cplusplus
}
#endif

#endif  /* DOS64_SAPPHIRE_SVG_H */
