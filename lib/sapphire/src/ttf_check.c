// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file ttf_check.c
 * @brief Checks a TrueType font's tables before FreeType reads them (D269).
 *
 * A corrupt font could make any renderer read out of bounds, so this validator walks the table
 * directory, the tables the TrueType driver reads (head, hhea, maxp, hmtx, loca, cmap) and every
 * glyph's own data, and refuses anything inconsistent, so sap_ttf_init() rejects a bad font instead
 * of crashing on it. CFF OpenType ('OTTO') fonts are refused until their tables are checked too.
 * The check is fuzzed on the host with libFuzzer (tests/fuzz/fuzz_ttf.c).
 */

#include "sap_ttf.h"

#include <string.h>

/** The largest font file accepted: 32 MiB. */
#define SAP_TTF_MAX_SIZE (32u * 1024u * 1024u)

/** The most tables a font may declare. */
#define SAP_TTF_MAX_TABLES 96

/** The deepest composite glyph nesting accepted. Composite glyphs can cycle, so cycles must be
 *  refused here. */
#define SAP_TTF_MAX_COMPOSITE_DEPTH 16

/* Big-endian readers; the caller has bounds-checked the bytes they read. */
static uint16_t be16(const unsigned char *p) { return (uint16_t)((uint16_t)(p[0] << 8) | p[1]); }

static uint32_t be32(const unsigned char *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static bool tag_is(const unsigned char *p, const char tag[4]) { return memcmp(p, tag, 4) == 0; }

/** A table record found in the directory. */
typedef struct
{
    const unsigned char *rec;
    bool                 present;
} ttf_table;

/** Finds the record of the table with @p tag in a directory of @p num records at @p dir. */
static ttf_table find_table(const unsigned char *dir, uint16_t num, const char tag[4])
{
    ttf_table t = {NULL, false};

    for(uint16_t i = 0; i < num; i++)
        if(tag_is(dir + i * 16, tag))
        {
            t.rec     = dir + i * 16;
            t.present = true;
            return t;
        }

    return t;
}

/** Reads a found table's data pointer and length into @p out and @p out_len; offsets are relative to
 *  @p data, the start of the file, in a collection's fonts as in a font alone. */
static void table_data(const unsigned char *data, ttf_table t, const unsigned char **out, uint32_t *out_len)
{
    *out     = data + be32(t.rec + 8);
    *out_len = be32(t.rec + 12);
}

/** The loca entry for glyph @p index: its offset into glyf. */
static uint32_t loca_entry(const unsigned char *loca, uint16_t loc_format, uint32_t index)
{
    return loc_format ? be32(loca + index * 4) : (uint32_t)be16(loca + index * 2) * 2;
}

/** Checks one glyph's data, mirroring the reads the TrueType driver makes so that a font passing this
 *  cannot make it read out of bounds. @p glyf and @p glyf_len are the glyf table, @p loca its
 *  index, @p num_glyphs the glyph count; composite components are checked recursively, with the
 *  nesting capped so that cycles are refused. */
static bool check_glyph(const unsigned char *glyf, uint32_t glyf_len, const unsigned char *loca,
                        uint16_t loc_format, uint16_t num_glyphs, uint32_t index, int depth)
{
    if(depth > SAP_TTF_MAX_COMPOSITE_DEPTH || index >= num_glyphs) return false;

    uint32_t start = loca_entry(loca, loc_format, index);
    uint32_t end   = loca_entry(loca, loc_format, index + 1);

    if(start > end || end > glyf_len) return false;
    if(start == end) return true;  /* an empty glyph */

    const unsigned char *g   = glyf + start;
    const unsigned char *end_p = glyf + end;
    uint32_t             len = end - start;

    if(len < 10) return false;

    int nc = (int16_t)be16(g);  /* numberOfContours, signed */

    if(nc == 0) return true;

    if(nc > 0)
    {
        /* A simple glyph: the contour endpoints, the instructions, the flags, then the x and y
         *  coordinates. */
        uint32_t need = 10 + (uint32_t)nc * 2 + 2;

        if(need > len) return false;

        /* The endpoints must strictly increase: the TrueType driver walks them as contour ends. */
        uint32_t prev = 0, n = 0;

        for(int j = 0; j < nc; j++)
        {
            uint32_t e = be16(g + 10 + j * 2);

            if(j > 0 && e <= prev) return false;
            prev = e;
        }

        n = prev + 1;  /* the point count: the last endpoint plus one */

        uint32_t ins = be16(g + 10 + nc * 2);

        if(need + ins > len) return false;

        const unsigned char *flags_at = g + need + ins;

        /* The flags, loaded exactly as the TrueType driver loads them: a byte a point, a repeat count
         *  after a flag with bit 3. */
        const unsigned char *p = flags_at;
        uint32_t             i = 0, flagcount = 0;
        uint8_t              flags = 0;

        while(i < n)
        {
            if(flagcount == 0)
            {
                if(p >= end_p) return false;
                flags = *p++;
                if(flags & 0x80) return false;  /* the reserved bit; 0x40 is OVERLAP_SIMPLE */
                if(flags & 8)
                {
                    if(p >= end_p) return false;
                    flagcount = *p++;
                }
            }
            else
                flagcount--;

            i++;
        }

        const unsigned char *x_at = p;
        const unsigned char *y_at = NULL;

        /* The x coordinates, then the y coordinates, re-walking the same flag stream. */
        for(int pass = 0; pass < 2; pass++)
        {
            const unsigned char *c = pass == 0 ? x_at : y_at;

            p = flags_at;
            i = 0;
            flagcount = 0;
            flags = 0;

            while(i < n)
            {
                if(flagcount == 0)
                {
                    flags = *p++;  /* the flag pass proved these reads in bounds */
                    if(flags & 8) flagcount = *p++;
                }
                else
                    flagcount--;

                if(pass == 0)
                {
                    if(flags & 2) c += 1;
                    else if(!(flags & 16)) c += 2;
                }
                else
                {
                    if(flags & 4) c += 1;
                    else if(!(flags & 32)) c += 2;
                }

                if(c > end_p) return false;
                i++;
            }

            if(pass == 0) y_at = c;  /* the y coordinates start where the x coordinates end */
        }

        return true;  /* trailing padding is allowed */
    }

    /* A composite glyph: components with their arguments and optional scale, mirroring
     *  the TrueType driver, which reads the arguments only when they are xy values. */
    const unsigned char *p = g + 10;
    int                  more = 1, components = 0;

    while(more)
    {
        if(components++ > 256) return false;
        if(p + 4 > end_p) return false;

        uint16_t flags = be16(p);
        uint16_t comp  = be16(p + 2);
        p += 4;

        if(comp >= num_glyphs) return false;

        /* Point-matched arguments: the TrueType driver may reject them, and without checks it would walk
         *  the component stream misaligned. */
        if(!(flags & 2)) return false;

        {
            uint32_t args = (flags & 1) ? 4 : 2;

            if(p + args > end_p) return false;
            p += args;
        }

        if(flags & 8)
        {
            if(p + 2 > end_p) return false;
            p += 2;
        }
        else if(flags & 0x40)
        {
            if(p + 4 > end_p) return false;
            p += 4;
        }
        else if(flags & 0x80)
        {
            if(p + 8 > end_p) return false;
            p += 8;
        }

        if(!check_glyph(glyf, glyf_len, loca, loc_format, num_glyphs, comp, depth + 1)) return false;

        more = flags & 0x20;
    }

    return true;
}

/** Checks one cmap subtable at @p sub, @p avail bytes left in the cmap table. Returns false when the
 *  subtable is malformed for the renderer to read. */
static bool check_cmap_subtable(const unsigned char *sub, uint32_t avail)
{
    if(avail < 2) return false;

    uint16_t format = be16(sub);
    uint32_t len, need;

    switch(format)
    {
        case 0:
        case 2:
        case 6:
            if(avail < 6) return false;
            len = be16(sub + 2);
            if(format == 0)
                need = 6 + 256;
            else if(format == 2)
                need = 6;
            else
            {
                if(avail < 10) return false;
                need = 10 + (uint32_t)be16(sub + 8) * 2;
            }
            if(len < need || len > avail) return false;
            break;

        case 4:
        {
            if(avail < 14) return false;

            uint16_t segx2 = be16(sub + 6);

            if(segx2 == 0 || (segx2 & 1)) return false;

            len  = be16(sub + 2);
            need = 14 + 2 + (uint32_t)segx2 * 4;

            if(len < need || len > avail) return false;

            /* The binary search fields must be the spec's own, or the driver's search reads
             *  outside the endCount array. */
            uint16_t segcount       = segx2 / 2;
            uint16_t search_range   = be16(sub + 8);
            uint16_t entry_selector = be16(sub + 10);
            uint16_t range_shift    = be16(sub + 12);
            uint16_t pow2 = 1, log = 0;

            while(pow2 * 2 <= segcount)
            {
                pow2 *= 2;
                log++;
            }

            if(search_range != pow2 * 2 || entry_selector != log || range_shift != segx2 - search_range)
                return false;

            /* Each segment's glyphIdArray lookups must stay inside the subtable: the TrueType driver
             *  reads at idRangeOffset[s] + offset + 2 * (cp - start), with cp up to the segment's
             *  end. */
            for(uint16_t s = 0; s < segcount; s++)
            {
                uint16_t last   = be16(sub + 14 + s * 2);
                uint16_t first  = be16(sub + 14 + segx2 + 2 + s * 2);
                uint16_t offset = be16(sub + 14 + segx2 * 3 + 2 + s * 2);

                if(first > last || offset == 0) continue;  /* never matched, or direct mapping */

                uint64_t at = 14 + (uint64_t)segx2 * 3 + 2 + s * 2 + offset +
                              (uint64_t)(last - first) * 2;

                if(at + 2 > len) return false;
            }
            break;
        }

        case 12:
        case 13:
            if(avail < 16) return false;
            len  = be32(sub + 4);
            need = 16 + (uint32_t)be32(sub + 12) * 12;
            if(len < need || len > avail) return false;
            break;

        default:
            /* A format the TrueType driver does not read (2, 8, 10, 14...): nothing to check here; the
             *  caller refuses it when it is the selected subtable. */
            return true;
    }

    return true;
}

/** Checks one sfnt's offset table, directory and tables at @p base within @p data, @p size bytes. */
static bool check_sfnt(const unsigned char *data, size_t size, size_t base)
{
    if(base > size || size - base < 12) return false;

    const unsigned char *sfnt = data + base;
    uint32_t             version = be32(sfnt);

    /* glyf TrueType only: CFF OpenType ('OTTO') is refused until its tables are checked too. */
    if(version != 0x00010000 && !tag_is(sfnt, "true")) return false;

    uint16_t num = be16(sfnt + 4);

    if(num == 0 || num > SAP_TTF_MAX_TABLES) return false;

    size_t dir_end = base + 12 + (size_t)num * 16;

    if(dir_end > size) return false;

    const unsigned char *dir = sfnt + 12;

    /* Every table must lie after the directory and inside the file, without overflow. */
    for(uint16_t i = 0; i < num; i++)
    {
        uint64_t off = be32(dir + i * 16 + 8);
        uint64_t len = be32(dir + i * 16 + 12);

        if(off < dir_end || off + len > size) return false;
    }

    /* The tables the TrueType driver reads. */
    ttf_table head = find_table(dir, num, "head");
    ttf_table hhea = find_table(dir, num, "hhea");
    ttf_table maxp = find_table(dir, num, "maxp");
    ttf_table hmtx = find_table(dir, num, "hmtx");
    ttf_table cmap = find_table(dir, num, "cmap");
    ttf_table glyf = find_table(dir, num, "glyf");
    ttf_table loca = find_table(dir, num, "loca");

    if(!head.present || !hhea.present || !maxp.present || !hmtx.present || !cmap.present) return false;
    if(!glyf.present || !loca.present) return false;

    const unsigned char *p;
    uint32_t             len;

    /* head: the magic, a sane unitsPerEm and a valid indexToLocFormat. */
    table_data(data, head, &p, &len);
    if(len < 54) return false;
    if(be32(p + 12) != 0x5F0F3CF5) return false;

    uint16_t units_per_em = be16(p + 18);
    uint16_t loc_format   = be16(p + 50);

    if(units_per_em < 16 || units_per_em > 16384) return false;
    if(loc_format > 1) return false;

    /* maxp: the version's own length and at least one glyph. */
    table_data(data, maxp, &p, &len);
    if(len < 6) return false;

    uint32_t maxp_version = be32(p);
    uint16_t num_glyphs   = be16(p + 4);

    if(maxp_version != 0x00010000 || len < 32) return false;
    if(num_glyphs == 0) return false;

    /* hhea: at least one and at most numGlyphs horizontal metrics. */
    table_data(data, hhea, &p, &len);
    if(len < 36) return false;

    uint16_t num_hmetrics = be16(p + 34);

    if(num_hmetrics == 0 || num_hmetrics > num_glyphs) return false;

    /* hmtx: the long metrics plus the left side bearings that follow. */
    table_data(data, hmtx, &p, &len);
    if((uint64_t)len < (uint64_t)num_hmetrics * 4 + (uint64_t)(num_glyphs - num_hmetrics) * 2) return false;

    /* loca: one entry more than there are glyphs, monotonic and inside glyf, and every glyph's own
     *  data sound for the TrueType driver to walk. */
    const unsigned char *loca_p, *glyf_p;
    uint32_t             loca_len, glyf_len;

    table_data(data, loca, &loca_p, &loca_len);
    table_data(data, glyf, &glyf_p, &glyf_len);

    uint32_t entry_size = loc_format ? 4 : 2;
    uint64_t need       = (uint64_t)(num_glyphs + 1) * entry_size;

    if(loca_len < need) return false;

    uint32_t prev = 0;

    for(uint32_t i = 0; i <= num_glyphs; i++)
    {
        uint32_t off = loca_entry(loca_p, loc_format, i);

        if(off < prev || off > glyf_len) return false;
        prev = off;
    }

    for(uint32_t i = 0; i < num_glyphs; i++)
        if(!check_glyph(glyf_p, glyf_len, loca_p, loc_format, num_glyphs, i, 0)) return false;

    /* cmap: version 0 and the encoding records inside the table. the renderer picks one subtable; every record must be sound, and it selects the last
     *  Microsoft Unicode (platform 3, encoding 1 or 10) or Unicode-platform (0) record, falling back
     *  to the Microsoft symbol (3, 0) one; only that subtable is ever read, so only it is checked
     *  deeply, and it must be a format the TrueType driver reads. */
    table_data(data, cmap, &p, &len);
    if(len < 4) return false;
    if(be16(p) != 0) return false;

    uint16_t cmap_num = be16(p + 2);

    if(cmap_num == 0 || cmap_num > 64) return false;
    if((uint64_t)4 + (uint64_t)cmap_num * 8 > len) return false;

    uint32_t selected = 0, symbol = 0;

    for(uint16_t i = 0; i < cmap_num; i++)
    {
        const unsigned char *rec = p + 4 + i * 8;
        uint16_t             platform = be16(rec);
        uint16_t             encoding = be16(rec + 2);
        uint32_t             sub_off  = be32(rec + 4);

        if(sub_off >= len) return false;

        if(platform == 3 && (encoding == 1 || encoding == 10))
            selected = sub_off;
        else if(platform == 3 && encoding == 0)
            symbol = sub_off;
        else if(platform == 0)
            selected = sub_off;
    }

    if(selected == 0) selected = symbol;
    if(selected == 0) return false;

    {
        const unsigned char *sub = p + selected;
        uint32_t             avail = len - selected;
        uint16_t             format;

        if(avail < 2) return false;
        format = be16(sub);

        if(!check_cmap_subtable(sub, avail)) return false;

        /* The formats the driver's charmap lookup handles. */
        if(format != 0 && format != 4 && format != 6 && format != 12 && format != 13) return false;
    }

    return true;
}

bool sap_ttf_check(const unsigned char *data, size_t size)
{
    if(!data || size < 12 || size > SAP_TTF_MAX_SIZE) return false;

    /* A collection: check the header and the first font, the first face
     *  returns. */
    if(tag_is(data, "ttcf"))
    {
        uint32_t num_fonts = be32(data + 8);

        if(num_fonts == 0 || num_fonts > 64) return false;
        if((uint64_t)12 + (uint64_t)num_fonts * 4 > size) return false;

        return check_sfnt(data, size, be32(data + 12));
    }

    return check_sfnt(data, size, 0);
}
