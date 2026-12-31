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
 * GEM's icons were one colour on a mask: each ICONBLK of a resource file names
 * a mask plane (which pixels are drawn) and a data plane (which of those take
 * the foreground). This tool follows the file's header to its ICONBLKs and
 * writes PNGs where the mask becomes the alpha channel, so Sapphire can show
 * them in colour with alpha.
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

/* ----- GEM .RSC structures, as PC GEM wrote them: little-endian words and longs. */

#define RSH_ICONBLK 6  /* The header's word: the offset of the ICONBLK array. */
#define RSH_NIB     26 /* The header's word: the number of ICONBLKs. */
#define RSH_SIZE    36 /* The header: 18 words. */

#define ICONBLK_SIZE 34
#define IB_PMASK     0  /* The offset of the mask plane, a long. */
#define IB_PDATA     4  /* The offset of the data plane, a long. */
#define IB_WICON     22 /* The icon's width in pixels, a word. */
#define IB_HICON     24 /* Its height. */

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* ----- The icons. */

typedef struct
{
    int      width, height;
    uint8_t *rgba; /* width * height pixels of four bytes. */
} gem_icon_t;

/** The bit at (@p x, @p y) of a plane at @p offset, @p stride bytes a row of 16-bit words, each word's leftmost
 *  pixel in its top bit. */
static int plane_bit(const uint8_t *data, uint32_t offset, uint32_t stride, int x, int y)
{
    uint16_t word = get16(data + offset + (size_t)y * stride + (size_t)(x / 16) * 2);

    return (word >> (15 - (x & 15))) & 1;
}

/**
 * Takes the icons of the .RSC file's ICONBLKs, each its mask and data planes, as RGBA:
 * mask bit 0: transparent; mask bit 1, data bit 1: foreground (black); mask bit 1, data bit 0: background (white).
 * Returns the number of icons in @p icons, which the caller frees, or -1 when the file is no resource file.
 */
static int extract_icons(const uint8_t *data, size_t size, gem_icon_t **icons)
{
    *icons = NULL;

    if(size < RSH_SIZE) return -1;

    uint32_t iconblk = get16(data + RSH_ICONBLK);
    int      nib     = get16(data + RSH_NIB);

    if(nib == 0) return 0;
    if((uint64_t)iconblk + (uint64_t)nib * ICONBLK_SIZE > size) return -1;

    *icons = calloc((size_t)nib, sizeof(gem_icon_t));
    if(!*icons) return -1;

    int count = 0;

    for(int i = 0; i < nib; i++)
    {
        const uint8_t *ib    = data + iconblk + (size_t)i * ICONBLK_SIZE;
        uint32_t       pmask = get32(ib + IB_PMASK), pdata = get32(ib + IB_PDATA);
        int            w = get16(ib + IB_WICON), h = get16(ib + IB_HICON);
        uint32_t       stride = (uint32_t)((w + 15) / 16) * 2;

        if(w <= 0 || h <= 0 || (uint64_t)pmask + (uint64_t)stride * (uint32_t)h > size ||
           (uint64_t)pdata + (uint64_t)stride * (uint32_t)h > size)
            continue;

        uint8_t *rgba = malloc((size_t)w * h * 4);
        if(!rgba) break;

        for(int y = 0; y < h; y++)
            for(int x = 0; x < w; x++)
            {
                uint8_t *px   = rgba + ((size_t)y * w + x) * 4;
                int      mask = plane_bit(data, pmask, stride, x, y);
                int      ink  = plane_bit(data, pdata, stride, x, y);

                px[0] = px[1] = px[2] = (mask && !ink) ? 255 : 0;
                px[3]                 = mask ? 255 : 0;
            }

        (*icons)[count++] = (gem_icon_t){w, h, rgba};
    }

    return count;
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
    gem_icon_t *icons = NULL;
    int         count = extract_icons(data, (size_t)size, &icons);
    free(data);

    if(count < 0)
    {
        fprintf(stderr, "rsc2png: %s is not a GEM resource file\n", input_path);
        return 1;
    }

    if(count == 0)
    {
        fprintf(stderr, "rsc2png: no icons found in %s\n", input_path);
        free(icons);
        return 1;
    }

    printf("rsc2png: %d icons found in %s\n", count, input_path);

    /* Converts each to PNG. */
    for(int i = 0; i < count; i++)
    {
        char out_path[512];
        snprintf(out_path, sizeof(out_path), "%s\\ICON_%d_%dx%d.PNG", output_dir, i, icons[i].width, icons[i].height);

        if(stbi_write_png(out_path, icons[i].width, icons[i].height, 4, icons[i].rgba, icons[i].width * 4))
            printf("  %s\n", out_path);
        else
            fprintf(stderr, "  failed: %s\n", out_path);

        free(icons[i].rgba);
    }

    free(icons);
    return 0;
}
