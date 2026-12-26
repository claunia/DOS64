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
 * @file gdos.c
 * @brief The parser of PC GEM's GDOS bitmap font files, after Digital Research's own VDI source
 * (DeltaSoft's FONTS.A86, DECODE.A86 and EQUATES.A86, GPL-2.0).
 *
 * A file is a 152-byte header, a horizontal offset table, a character offset table and a 1bpp raster
 * form, raw or compressed (the header's flags bit 0x20). The offset table holds cumulative pixel
 * columns: the form is a glyph atlas, character i occupying columns [off[i], off[i+1]) over all rows.
 * A file whose character range does not fit one section chains further sections through the header's
 * next-set offset (an absolute file offset); the sections are merged here into one font.
 *
 * The compressed form is a bit stream, read in 16-bit little-endian words MSB first (so the bytes of
 * each pair are swapped), of alternating zero-runs with prefix-coded lengths and one-runs in unary,
 * starting one imagined zero bit before the form; after decoding, each row but the first is the XOR
 * of itself and the row above, which is undone top-down.
 */

#include "gemfonts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GDOS_HEADER_SIZE 152
#define GDOS_MAX_SECTIONS 16
#define GDOS_FLAG_COMPRESSED 0x20

/* Header field offsets (EQUATES.A86). */
#define GDOS_OFF_ID 0
#define GDOS_OFF_POINT 2
#define GDOS_OFF_NAME 4
#define GDOS_OFF_FIRST_ADE 36
#define GDOS_OFF_LAST_ADE 38
#define GDOS_OFF_TOP 40
#define GDOS_OFF_ASCENT 42
#define GDOS_OFF_DESCENT 46
#define GDOS_OFF_MAX_CELL 52
#define GDOS_OFF_FLAGS 66
#define GDOS_OFF_HOR_TABLE 68
#define GDOS_OFF_OFF_TABLE 72
#define GDOS_OFF_DAT_TABLE 76
#define GDOS_OFF_FORM_WIDTH 80
#define GDOS_OFF_FORM_HEIGHT 82
#define GDOS_OFF_NEXT_SET 88
#define GDOS_OFF_COMPRESSED_SIZE 150

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

/* ----- The compressed form's bit stream (DECODE.A86). */

typedef struct
{
    const uint8_t *data;
    size_t         size;
    size_t         pos;
    uint32_t       cur;
    int            bits_left;
} bit_reader;

/** Reads one bit, MSB first out of 16-bit little-endian words; -1 when the data is exhausted. */
static int read_bit(bit_reader *br)
{
    if(br->bits_left == 0)
    {
        if(br->pos + 2 > br->size) return -1;

        uint32_t b0 = br->data[br->pos];
        uint32_t b1 = br->data[br->pos + 1];
        br->pos += 2;
        br->cur = (b1 << 8) | b0; /* lodsw: AL is the first byte, AH the second; bit 15 goes first. */
        br->bits_left = 16;
    }

    int bit = (int)((br->cur >> 15) & 1);
    br->cur = (br->cur << 1) & 0xFFFF;
    br->bits_left--;
    return bit;
}

/** Decodes a compressed raster form of @p fw bytes a row and @p fh rows from @p enc into @p form,
 *  undoing the vertical XOR delta. Returns false when the stream is corrupt or exhausted early. */
static bool decode_form(const uint8_t *enc, size_t enc_size, uint8_t *form, uint16_t fw, uint16_t fh)
{
    size_t total_bits = (size_t)fw * fh * 8;
    bit_reader br = {enc, enc_size, 0, 0, 0};
    int64_t f = -1; /* The destination cursor in form bits; -1 is the imagined zero before the form. */

    memset(form, 0, (size_t)fw * fh);

    for(;;)
    {
        /* A zero-run: z leading zero bits, a 1 terminator, then the length's bits. */
        int z = 0, bit;

        while((bit = read_bit(&br)) == 0)
            if(++z > 14) return false; /* Longer runs would not fit the 16-bit count field. */

        if(bit < 0) return false;

        int      k       = z == 0 ? 3 : z + 2;
        uint32_t preload = z == 0 ? 0 : 1;
        uint32_t v       = 0;

        for(int i = 0; i < k; i++)
        {
            bit = read_bit(&br);
            if(bit < 0) return false;
            v = (v << 1) | (uint32_t)bit;
        }

        uint32_t field = ((preload << k) | v) & 0xFFFF;
        uint32_t count;
        bool     no_alternation;

        if(field == 0xFFFF) { count = 0xFFFF; no_alternation = true; } /* The 64K-1 case. */
        else                { count = field + 1; no_alternation = false; }

        f += count;
        if(f >= (int64_t)total_bits) break; /* The cursor left the form: done, possibly mid-run. */
        if(no_alternation) continue;         /* Another zero-run follows, with no one-run between. */

        /* A one-run: each 1 bit sets one pixel, a 0 bit ends the run; the first pixel is implicit. */
        for(;;)
        {
            if(f >= 0 && f < (int64_t)total_bits) form[f >> 3] |= (uint8_t)(0x80 >> (f & 7));
            f++;
            if(f >= (int64_t)total_bits) break;

            bit = read_bit(&br);
            if(bit < 0) return false;
            if(bit == 0) break;
        }

        if(f >= (int64_t)total_bits) break;
    }

    /* Undo the vertical XOR delta, top-down: each row but the first against the row above it. */
    for(uint16_t r = 1; r < fh; r++)
        for(uint16_t i = 0; i < fw; i++)
            form[(size_t)r * fw + i] ^= form[(size_t)(r - 1) * fw + i];

    return true;
}

/* ----- The glyph atlas. */

/** Copies @p width pixel columns starting at bit column @p src_col of @p src (@p src_stride bytes a row)
 *  into @p dst at bit column @p dst_col, over @p rows rows. */
static void copy_columns(uint8_t *dst, uint16_t dst_stride, uint32_t dst_col, const uint8_t *src,
                         uint16_t src_stride, uint32_t src_col, uint32_t width, uint16_t rows)
{
    for(uint16_t r = 0; r < rows; r++)
        for(uint32_t c = 0; c < width; c++)
        {
            uint32_t sc = src_col + c;
            uint32_t dc = dst_col + c;

            if(src[(size_t)r * src_stride + (sc >> 3)] & (0x80 >> (sc & 7)))
                dst[(size_t)r * dst_stride + (dc >> 3)] |= (uint8_t)(0x80 >> (dc & 7));
        }
}

/** Appends one section's glyphs to @p out, packing them at the running column @p col. */
static bool append_section(const uint8_t *data, size_t size, size_t sec, gem_font *out, uint32_t *col,
                           uint16_t *cell_height, uint16_t *baseline)
{
    if(sec + GDOS_HEADER_SIZE > size) return false;

    const uint8_t *h = data + sec;

    uint16_t first   = rd16(h + GDOS_OFF_FIRST_ADE);
    uint16_t last    = rd16(h + GDOS_OFF_LAST_ADE);
    uint16_t flags   = rd16(h + GDOS_OFF_FLAGS);
    uint16_t hor_off = rd16(h + GDOS_OFF_HOR_TABLE);
    uint16_t off_off = rd16(h + GDOS_OFF_OFF_TABLE);
    uint16_t dat_off = rd16(h + GDOS_OFF_DAT_TABLE);
    uint16_t fw      = rd16(h + GDOS_OFF_FORM_WIDTH);
    uint16_t fh      = rd16(h + GDOS_OFF_FORM_HEIGHT);
    uint16_t top     = rd16(h + GDOS_OFF_TOP);

    if(first > last || last > 255 || fw == 0 || fh == 0) return false;

    size_t nchars = (size_t)(last - first + 1);

    /* The tables and the form must lie inside the file, the tables before the form. */
    if(hor_off < GDOS_HEADER_SIZE || off_off < hor_off || dat_off < off_off) return false;
    if(sec + dat_off > size) return false;
    if(sec + hor_off + nchars * 2 > size || sec + off_off + (nchars + 1) * 2 > size) return false;

    /* The raster form, raw or decoded. */
    size_t   form_size = (size_t)fw * fh;
    uint8_t *form      = malloc(form_size);

    if(!form) return false;

    bool ok = false;

    if(flags & GDOS_FLAG_COMPRESSED)
    {
        uint16_t cs = rd16(h + GDOS_OFF_COMPRESSED_SIZE);

        /* The compressed data runs from the horizontal table to the end of the section's data. */
        if(cs < dat_off - hor_off || sec + hor_off + cs > size) goto done;
        if(!decode_form(data + sec + dat_off, cs - (dat_off - hor_off), form, fw, fh)) goto done;
    }
    else
    {
        if(sec + dat_off + form_size > size) goto done;
        memcpy(form, data + sec + dat_off, form_size);
    }

    /* The offset table: cumulative pixel columns, monotonic, within the form's width. */
    const uint8_t *off_table = data + sec + off_off;
    uint32_t       prev      = 0;

    for(size_t i = 0; i <= nchars; i++)
    {
        uint32_t c = rd16(off_table + i * 2);
        if(c < prev || c > (uint32_t)fw * 8) goto done;
        prev = c;
    }

    /* The section's metrics must match the font's (the first section set them). */
    if(*cell_height != 0 && (*cell_height != fh || *baseline != top)) goto done;

    /* The merged font spans every section's character range. */
    if(out->first > first) out->first = first;
    if(out->last < last)   out->last  = last;

    if(*cell_height == 0)
    {
        *cell_height = fh;
        *baseline    = top;

        /* The face name and point size, from the first section. */
        char face[33];
        memcpy(face, h + GDOS_OFF_NAME, 32);
        face[32] = 0;
        snprintf(out->name, sizeof(out->name), "%s %u", face, rd16(h + GDOS_OFF_POINT));
        out->ascent  = rd16(h + GDOS_OFF_ASCENT);
        out->descent = rd16(h + GDOS_OFF_DESCENT);
    }

    /* The horizontal offset table is read for its bounds but not applied: the advance is the
     *  character's columns in the offset table, and the table is all zeroes in these fonts but two
     *  entries of 256 in AA0100GV.VGA, which look like sentinel data rather than advances. */

    /* Pack each character's columns into the output atlas, in character order. */
    for(size_t i = 0; i < nchars; i++)
    {
        uint32_t c0 = rd16(off_table + i * 2);
        uint32_t c1 = rd16(off_table + i * 2 + 2);
        uint16_t code = (uint16_t)(first + i);
        uint32_t w = c1 - c0;

        if(w > 255) goto done;
        if(*col + w > (uint32_t)out->stride * 8) goto done;

        copy_columns(out->atlas, out->stride, *col, form, fw, c0, w, fh);

        out->widths[code]   = (uint8_t)w;
        out->present[code]  = true;
        *col += w;
    }

    ok = true;

done:
    free(form);
    return ok;
}

bool gdos_load(const uint8_t *data, size_t size, gem_font *out)
{
    if(!data || !out || size < GDOS_HEADER_SIZE) return false;

    memset(out, 0, sizeof(*out));
    out->first = 0xFFFF;

    /* First walk: validate the section chain and size the atlas for the sum of all sections' columns
     *  and the tallest cell. */
    uint32_t total_cols = 0;
    uint16_t max_fh     = 0;
    size_t   sec        = 0;
    int      sections   = 0;

    for(; sections < GDOS_MAX_SECTIONS; sections++)
    {
        if(sec + GDOS_HEADER_SIZE > size) return false;

        const uint8_t *h = data + sec;
        uint16_t first   = rd16(h + GDOS_OFF_FIRST_ADE);
        uint16_t last    = rd16(h + GDOS_OFF_LAST_ADE);
        uint16_t fw      = rd16(h + GDOS_OFF_FORM_WIDTH);
        uint16_t fh      = rd16(h + GDOS_OFF_FORM_HEIGHT);
        uint16_t off_off = rd16(h + GDOS_OFF_OFF_TABLE);

        if(first > last || last > 255 || fw == 0 || fh == 0) return false;
        if(off_off < GDOS_HEADER_SIZE) return false;

        size_t nchars = (size_t)(last - first + 1);

        if(sec + off_off + (nchars + 1) * 2 > size) return false;

        total_cols += rd16(data + sec + off_off + nchars * 2); /* The section's last column. */
        if(fh > max_fh) max_fh = fh;

        uint16_t next = rd16(h + GDOS_OFF_NEXT_SET);

        if(next == 0) { sections++; break; }
        if(next <= sec || next + GDOS_HEADER_SIZE > size) return false;
        sec = next;
    }

    if(sections == 0 || sections >= GDOS_MAX_SECTIONS || total_cols == 0 || total_cols > 0xFFFF) return false;

    out->stride = (uint16_t)((total_cols + 7) / 8);
    out->atlas  = calloc((size_t)out->stride * max_fh, 1);

    if(!out->atlas) return false;

    /* Second walk: parse and pack each section. */
    uint32_t col         = 0;
    uint16_t cell_height = 0, baseline = 0;
    sec = 0;

    for(int section = 0; section < sections; section++)
    {
        if(!append_section(data, size, sec, out, &col, &cell_height, &baseline))
        {
            gem_font_free(out);
            return false;
        }

        sec = rd16(data + sec + GDOS_OFF_NEXT_SET);
    }

    if(out->first > out->last) { gem_font_free(out); return false; }

    out->cell_height = cell_height;
    out->baseline    = baseline;

    /* Characters in the range with no section keep width 0 and no glyph. */
    return true;
}

void gem_font_free(gem_font *font)
{
    if(!font) return;
    free(font->atlas);
    font->atlas = NULL;
}
