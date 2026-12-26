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
 * @file fuzz_svg.c
 * @brief libFuzzer target for Sapphire's SVG validation and rendering (D344).
 *
 * Feeds arbitrary bytes to the SVG validator and parser, checking that bad
 * icons are refused without crashing. Built on the host with:
 *
 *   clang -fsanitize=fuzzer,address -I third_party/nanosvg -I lib/sapphire/src \
 *       tests/fuzz/fuzz_svg.c -o fuzz_svg
 *
 * Run with: ./fuzz_svg -max_len=65536 corpus/
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Pulls in the validation and rendering code with nanosvg. */
#define NANOSVG_IMPLEMENTATION
#include "nanosvg.h"
#define NANOSVGRAST_IMPLEMENTATION
#include "nanosvgrast.h"

/* Mirrors sap_svg_validate from apps/sapphire/svg.c (D344). */
#define SVG_MAX_SIZE      (64 * 1024)
#define SVG_MAX_DIMENSION 4096

static bool svg_validate(const char *data, size_t size)
{
    if(!data || size == 0 || size > SVG_MAX_SIZE) return false;

    for(size_t i = 0; i < size; i++)
        if(data[i] == '\0') return false;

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

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if(size > SVG_MAX_SIZE) return 0;

    /* Validation must never crash, whatever the input. */
    bool valid = svg_validate((const char *)data, size);

    if(!valid) return 0;

    /* If validation passed, parsing must also not crash. */
    char *copy = malloc(size + 1);
    if(!copy) return 0;
    memcpy(copy, data, size);
    copy[size] = '\0';

    NSVGimage *image = nsvgParse(copy, "px", 96.0f);
    free(copy);

    if(!image) return 0;

    /* Refuse unreasonably large dimensions, as the host does. */
    if(image->width > SVG_MAX_DIMENSION || image->height > SVG_MAX_DIMENSION ||
       image->width <= 0 || image->height <= 0)
    {
        nsvgDelete(image);
        return 0;
    }

    /* Rasterize at a small size; must not crash. */
    NSVGrasterizer *rast = nsvgCreateRasterizer();
    if(rast)
    {
        unsigned char pixels[32 * 32 * 4];
        memset(pixels, 0, sizeof(pixels));

        float scale_x = 32.0f / image->width;
        float scale_y = 32.0f / image->height;
        float scale = scale_x < scale_y ? scale_x : scale_y;

        nsvgRasterize(rast, image, 0, 0, scale, pixels, 32, 32, 32 * 4);
        nsvgDeleteRasterizer(rast);
    }

    nsvgDelete(image);
    return 0;
}
