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
 * @file rsc2png.c
 * @brief Converts GEM .RSC file icons to PNG with alpha (D344).
 *
 * GEM's icons were one colour on a mask: an IBITMAP holds a mask plane (which
 * pixels are drawn) and an image plane (which of those take the foreground).
 * This tool extracts them and writes PNGs where the mask becomes the alpha
 * channel, so Sapphire can show them in colour with alpha.
 *
 * Builds with the DOS64 SDK and runs on DOS64 itself:
 *
 *   rsc2png INPUT.RSC [OUTPUT_DIR]
 *
 * PNG writing uses stb_image_write (public domain, third_party/stb).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

/* ----- GEM .RSC structures (little-endian, packed). */

#pragma pack(push, 1)

typedef struct
{
    uint16_t version;
    uint16_t object_offset;
    uint16_t num_objects;
    uint16_t tedinfo_offset;
    uint16_t num_tedinfos;
    uint16_t iconblk_offset;
    uint16_t num_iconblks;
    uint16_t bitblk_offset;
    uint16_t num_bitblks;
    uint16_t string_offset;
    uint16_t num_strings;
    uint16_t string_size;
    uint16_t free_string_offset;
    uint16_t num_free_strings;
} rsc_header_t;

/* An IBITMAP header, followed by mask rows then image rows. */
typedef struct
{
    int16_t width;   /* In pixels, a multiple of 16. */
    int16_t height;
    int16_t planes;  /* Always 1 for monochrome icons. */
} ibitmap_header_t;

#pragma pack(pop)

/* ----- IBITMAP extraction. */

typedef struct
{
    int      width, height;
    int      row_bytes;
    uint8_t *mask;   /* row_bytes * height bytes. */
    uint8_t *image;  /* row_bytes * height bytes. */
} gem_icon_t;

/**
 * Scans the .RSC data for plausible IBITMAP headers and extracts them.
 * An IBITMAP starts with width (multiple of 16, 8-128), height (1-128),
 * planes=1, followed by mask rows then image rows.
 */
static int extract_icons(const uint8_t *data, size_t size, gem_icon_t *icons, int max_icons)
{
    int count = 0;
    size_t offset = 0;

    while(offset + sizeof(ibitmap_header_t) < size && count < max_icons)
    {
        ibitmap_header_t hdr;
        memcpy(&hdr, data + offset, sizeof(hdr));

        int w = hdr.width, h = hdr.height, p = hdr.planes;

        if(w > 0 && w <= 128 && w % 16 == 0 && h > 0 && h <= 128 && p == 1)
        {
            int row_bytes = (w + 15) / 16 * 2;
            size_t plane_size = (size_t)row_bytes * h;
            size_t total = sizeof(hdr) + plane_size * 2;

            if(offset + total <= size)
            {
                gem_icon_t *icon = &icons[count];
                icon->width = w;
                icon->height = h;
                icon->row_bytes = row_bytes;
                icon->mask = malloc(plane_size);
                icon->image = malloc(plane_size);

                if(!icon->mask || !icon->image)
                {
                    free(icon->mask);
                    free(icon->image);
                    break;
                }

                memcpy(icon->mask, data + offset + sizeof(hdr), plane_size);
                memcpy(icon->image, data + offset + sizeof(hdr) + plane_size, plane_size);

                count++;
                offset += total;
                continue;
            }
        }

        offset += 2;
    }

    return count;
}

/* ----- IBITMAP to RGBA conversion. */

/**
 * Converts a GEM IBITMAP (mask + image planes) to RGBA pixels.
 * mask bit = 0: transparent (alpha = 0)
 * mask bit = 1, image bit = 0: background (white)
 * mask bit = 1, image bit = 1: foreground (black)
 */
static uint8_t *ibitmap_to_rgba(const gem_icon_t *icon)
{
    size_t npixels = (size_t)icon->width * icon->height;
    uint8_t *rgba = malloc(npixels * 4);

    if(!rgba) return NULL;

    for(int y = 0; y < icon->height; y++)
    {
        for(int x = 0; x < icon->width; x++)
        {
            int byte_idx = y * icon->row_bytes + x / 8;
            int bit = 7 - (x % 8);

            int mask_bit = (icon->mask[byte_idx] >> bit) & 1;
            int image_bit = (icon->image[byte_idx] >> bit) & 1;

            size_t idx = ((size_t)y * icon->width + x) * 4;

            if(mask_bit == 0)
            {
                rgba[idx + 0] = 0;
                rgba[idx + 1] = 0;
                rgba[idx + 2] = 0;
                rgba[idx + 3] = 0;  /* Transparent. */
            }
            else if(image_bit == 1)
            {
                rgba[idx + 0] = 0;
                rgba[idx + 1] = 0;
                rgba[idx + 2] = 0;
                rgba[idx + 3] = 255;  /* Foreground: black. */
            }
            else
            {
                rgba[idx + 0] = 255;
                rgba[idx + 1] = 255;
                rgba[idx + 2] = 255;
                rgba[idx + 3] = 255;  /* Background: white. */
            }
        }
    }

    return rgba;
}

/* ----- Main. */

int main(int argc, char **argv)
{
    static const char usage[] = "Takes the icons out of a GEM resource file and writes each as a PNG picture.\n\n"
                                "RSC2PNG [drive:][path]input-file [[drive:]directory]\n\n"
                                "  input-file  The GEM resource file (.RSC) to read.\n"
                                "  directory   Where the pictures are written, the current directory by default.\n";

    if(argc > 1 && strcmp(argv[1], "/?") == 0)
    {
        fputs(usage, stdout);
        return 0;
    }

    if(argc < 2)
    {
        fputs(usage, stderr);
        return 1;
    }

    const char *input_path = argv[1];
    const char *output_dir = argc > 2 ? argv[2] : ".";

    /* Reads the whole .RSC file. */
    FILE *f = fopen(input_path, "rb");
    if(!f)
    {
        fprintf(stderr, "rsc2png: cannot open %s\n", input_path);
        return 1;
    }

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    if(size <= 0 || size > 4 * 1024 * 1024)
    {
        fprintf(stderr, "rsc2png: bad file size %ld\n", size);
        fclose(f);
        return 1;
    }

    uint8_t *data = malloc((size_t)size);
    if(!data)
    {
        fprintf(stderr, "rsc2png: out of memory\n");
        fclose(f);
        return 1;
    }

    if(fread(data, 1, (size_t)size, f) != (size_t)size)
    {
        fprintf(stderr, "rsc2png: cannot read %s\n", input_path);
        free(data);
        fclose(f);
        return 1;
    }
    fclose(f);

    /* Extracts the icons. */
    gem_icon_t icons[32];
    memset(icons, 0, sizeof(icons));

    int count = extract_icons(data, (size_t)size, icons, 32);
    free(data);

    if(count == 0)
    {
        fprintf(stderr, "rsc2png: no icons found in %s\n", input_path);
        return 1;
    }

    printf("rsc2png: %d icons found in %s\n", count, input_path);

    /* Converts each to PNG. */
    for(int i = 0; i < count; i++)
    {
        uint8_t *rgba = ibitmap_to_rgba(&icons[i]);
        if(!rgba) continue;

        char out_path[512];
        snprintf(out_path, sizeof(out_path), "%s\\ICON_%d_%dx%d.PNG",
                 output_dir, i, icons[i].width, icons[i].height);

        if(stbi_write_png(out_path, icons[i].width, icons[i].height, 4, rgba,
                          icons[i].width * 4))
            printf("  %s\n", out_path);
        else
            fprintf(stderr, "  failed: %s\n", out_path);

        free(rgba);
        free(icons[i].mask);
        free(icons[i].image);
    }

    return 0;
}
