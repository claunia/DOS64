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
 * @file main.c
 * @brief gemfonts's command line: gemfonts <input> <output>, converting one GEM bitmap font file
 * (a GDOS .VGA or another device's file, or a PSF system font) to an .SBF file of Sapphire's format.
 */

#include "gemfonts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** Reads a whole file into a freshly allocated buffer. Returns NULL when unreadable or empty. */
static uint8_t *read_file(const char *path, size_t *size_out)
{
    FILE *f = fopen(path, "rb");

    if(!f) return NULL;

    if(fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }

    long size = ftell(f);

    if(size <= 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }

    uint8_t *data = malloc((size_t)size);

    if(!data) { fclose(f); return NULL; }

    if(fread(data, 1, (size_t)size, f) != (size_t)size)
    {
        free(data);
        fclose(f);
        return NULL;
    }

    fclose(f);
    *size_out = (size_t)size;
    return data;
}

/** The input file's base name, without its extension, for naming PSF fonts. */
static void base_name(const char *path, char *out, size_t cap)
{
    const char *base = strrchr(path, '/');
    const char *back = strrchr(path, '\\');
    if(back && (!base || back > base)) base = back;
    base = base ? base + 1 : path;

    const char *dot = strrchr(base, '.');
    size_t      len = dot && dot > base ? (size_t)(dot - base) : strlen(base);

    if(len >= cap) len = cap - 1;
    memcpy(out, base, len);
    out[len] = 0;
}

int main(int argc, char **argv)
{
    /* --double before the files: the font at twice its size (D464). */
    bool twice = argc == 4 && !strcmp(argv[1], "--double");

    if(argc != 3 && !twice)
    {
        fprintf(stderr, "usage: gemfonts [--double] <input> <output>\n");
        return 1;
    }

    if(twice) argv++;

    size_t size = 0;
    uint8_t *data = read_file(argv[1], &size);

    if(!data)
    {
        fprintf(stderr, "gemfonts: cannot read %s\n", argv[1]);
        return 1;
    }

    gem_font font;
    bool     ok = false;

    memset(&font, 0, sizeof(font));

    /* A PSF system font by its magic; otherwise a GDOS bitmap font. */
    if(size >= 4 && data[0] == 0x36 && data[1] == 0x04)
    {
        char name[64];
        base_name(argv[1], name, sizeof(name));
        ok = psf_load(data, size, name, &font);
    }
    else
        ok = gdos_load(data, size, &font);

    free(data);

    if(!ok)
    {
        fprintf(stderr, "gemfonts: %s is not a valid GEM bitmap font\n", argv[1]);
        return 1;
    }

    if(twice && !gem_font_double(&font))
    {
        fprintf(stderr, "gemfonts: %s cannot be doubled\n", argv[1]);
        gem_font_free(&font);
        return 1;
    }

    uint8_t *sbf = NULL;
    size_t   sbf_size = 0;

    if(!sbf_serialize(&font, &sbf, &sbf_size))
    {
        fprintf(stderr, "gemfonts: %s cannot be represented as an .SBF file\n", argv[1]);
        gem_font_free(&font);
        return 1;
    }

    gem_font_free(&font);

    FILE *out = fopen(argv[2], "wb");

    if(!out)
    {
        fprintf(stderr, "gemfonts: cannot write %s\n", argv[2]);
        free(sbf);
        return 1;
    }

    bool written = fwrite(sbf, 1, sbf_size, out) == sbf_size;

    fclose(out);
    free(sbf);

    if(!written)
    {
        fprintf(stderr, "gemfonts: cannot write %s\n", argv[2]);
        return 1;
    }

    return 0;
}
