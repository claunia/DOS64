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
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file cpi.c
 * @brief Reading code page fonts from CPI files.
 *
 * Layout of a FONT file: a 23-byte file header pointing to the font information header, which holds the number of code
 * pages; then a linked list of code page entry headers, each pointing to a code page information header followed by
 * its fonts. In the FONT format the offsets are from the start of the file, in FONT.NT from the start of each code page
 * entry header.
 */

#include <base/string.h>

#include <cpi/cpi.h>

#define FILE_HEADER_SIZE  23
#define ENTRY_HEADER_SIZE 28
#define INFO_HEADER_SIZE  6
#define FONT_HEADER_SIZE  6
#define DEVICE_SCREEN     1
#define MAX_CODEPAGES     256  ///< Guards against loops in a corrupt list.

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p) { return (uint32_t)get16(p) | (uint32_t)get16(p + 2) << 16; }

static int fits(uint64_t offset, uint64_t length, uint64_t size) { return offset <= size && length <= size - offset; }

const char *cpi_status_text(cpi_status status)
{
    switch(status)
    {
        case CPI_OK:
            return "success";
        case CPI_TRUNCATED:
            return "file is truncated or corrupt";
        case CPI_NOT_CPI:
            return "not a CPI file";
        case CPI_UNSUPPORTED:
            return "unsupported CPI format";
        case CPI_NOT_FOUND:
            return "no such font";
    }

    return "unknown error";
}

/** Called for each screen code page; returns nonzero to stop. */
typedef int (*visitor)(void *context, uint16_t codepage, const uint8_t *info, uint64_t info_size);

static cpi_status walk(const uint8_t *f, size_t size, visitor visit, void *context)
{
    if(size < FILE_HEADER_SIZE) return CPI_TRUNCATED;

    if(f[0] == 0x7F && !base_memcmp(f + 1, "DRFONT ", 7)) return CPI_UNSUPPORTED;

    if(f[0] != 0xFF || base_memcmp(f + 1, "FONT", 4)) return CPI_NOT_CPI;

    int      nt          = !base_memcmp(f + 1, "FONT.NT", 7);
    uint32_t info_header = get32(f + 19);

    if(!fits(info_header, 2, size)) return CPI_TRUNCATED;

    uint16_t codepages = get16(f + info_header);
    uint64_t entry     = info_header + 2;

    if(codepages > MAX_CODEPAGES) return CPI_TRUNCATED;

    for(uint16_t i = 0; i < codepages; i++)
    {
        if(!fits(entry, ENTRY_HEADER_SIZE, size)) return CPI_TRUNCATED;

        const uint8_t *e        = f + entry;
        uint32_t       next     = get32(e + 2);
        uint16_t       device   = get16(e + 6);
        uint16_t       codepage = get16(e + 16);
        uint64_t       info     = get32(e + 24);

        if(nt)
        {
            next = next ? (uint32_t)(entry + next) : 0;
            info += entry;
        }

        if(device == DEVICE_SCREEN)
        {
            if(!fits(info, INFO_HEADER_SIZE, size)) return CPI_TRUNCATED;

            if(get16(f + info) != 1) return CPI_UNSUPPORTED;  // Version 1: uncompressed FONT data

            if(visit(context, codepage, f + info, size - info)) return CPI_OK;
        }

        // The last entry's next offset is often 0 or points at the end of the file.
        if(i + 1 < codepages)
        {
            if(next <= entry) return CPI_TRUNCATED;

            entry = next;
        }
    }

    return CPI_NOT_FOUND;
}

typedef struct
{
    uint16_t   codepage;
    uint8_t    height;
    cpi_font  *font;
    cpi_status status;
} find_context;

static int find_visitor(void *context, uint16_t codepage, const uint8_t *info, uint64_t info_size)
{
    find_context *c = context;

    if(codepage != c->codepage) return 0;

    uint16_t fonts = get16(info + 2);
    uint64_t at    = INFO_HEADER_SIZE;

    for(uint16_t i = 0; i < fonts; i++)
    {
        if(!fits(at, FONT_HEADER_SIZE, info_size))
        {
            c->status = CPI_TRUNCATED;
            return 1;
        }

        const uint8_t *h      = info + at;
        uint8_t        height = h[0], width = h[1];
        uint16_t       count = get16(h + 4);
        uint32_t       glyph = (uint32_t)height * ((width + 7u) / 8u);
        uint64_t       bytes = (uint64_t)glyph * count;

        if(!fits(at + FONT_HEADER_SIZE, bytes, info_size))
        {
            c->status = CPI_TRUNCATED;
            return 1;
        }

        if(height == c->height)
        {
            *c->font  = (cpi_font){codepage, width, height, count, glyph, h + FONT_HEADER_SIZE};
            c->status = CPI_OK;
            return 1;
        }

        at += FONT_HEADER_SIZE + bytes;
    }

    return 0;
}

cpi_status cpi_find_font(const void *file, size_t size, uint16_t codepage, uint8_t height, cpi_font *font)
{
    find_context context = {codepage, height, font, CPI_NOT_FOUND};
    cpi_status   status  = walk(file, size, find_visitor, &context);

    if(status != CPI_OK && status != CPI_NOT_FOUND) return status;

    return context.status;
}

typedef struct
{
    uint16_t *codepages;
    uint32_t  max;
    uint32_t  count;
} list_context;

static int list_visitor(void *context, uint16_t codepage, const uint8_t *info, uint64_t info_size)
{
    list_context *c = context;

    (void)info;
    (void)info_size;

    if(c->count < c->max) c->codepages[c->count] = codepage;

    c->count++;

    return 0;
}

cpi_status cpi_list_codepages(const void *file, size_t size, uint16_t *codepages, uint32_t max, uint32_t *count)
{
    list_context context = {codepages, max, 0};
    cpi_status   status  = walk(file, size, list_visitor, &context);

    *count = context.count;

    return status == CPI_NOT_FOUND ? CPI_OK : status;
}