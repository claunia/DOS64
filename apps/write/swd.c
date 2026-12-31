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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file swd.c
 * @brief WRITE.APP's own document format, a single chunked .SWD file; see swd.h and D494.
 *
 * The format is the model (doc.h), so this file only serializes and parses: saving splits the
 * model's buffer at its NUL separators and writes each paragraph payload verbatim as a TEXT
 * entry; loading joins the TEXT payloads back with NUL separators. The format's command (02) and
 * picture (03) markers and the IMGS chunk are defined but not written yet — the embedded commands
 * stay plain ".." text lines (their own increment) and no picture exists yet (Insert Graphics) —
 * and unknown chunks are skipped, so later versions extend without breaking this reader.
 */

#include "swd.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ----- A growable byte buffer with a sticky failure flag. */

typedef struct
{
    uint8_t *buf;
    size_t   len, cap;
    bool     failed;
} wt_buf;

static void buf_put(wt_buf *b, const void *data, size_t n)
{
    if(b->failed || !n) return;

    if(b->len + n > b->cap)
    {
        size_t  cap = b->cap ? b->cap : 256;
        uint8_t *nb;

        while(cap < b->len + n) cap *= 2;

        nb = realloc(b->buf, cap);

        if(!nb)
        {
            b->failed = true;
            return;
        }

        b->buf = nb;
        b->cap = cap;
    }

    memcpy(b->buf + b->len, data, n);
    b->len += n;
}

static void buf_u8(wt_buf *b, unsigned v)
{
    uint8_t byte = (uint8_t)v;
    buf_put(b, &byte, 1);
}

static void buf_u16(wt_buf *b, unsigned v)
{
    uint8_t bytes[2] = {(uint8_t)(v & 0xFF), (uint8_t)(v >> 8)};
    buf_put(b, bytes, 2);
}

static void buf_u32(wt_buf *b, uint32_t v)
{
    uint8_t bytes[4] = {(uint8_t)(v & 0xFF), (uint8_t)((v >> 8) & 0xFF), (uint8_t)((v >> 16) & 0xFF),
                        (uint8_t)((v >> 24) & 0xFF)};
    buf_put(b, bytes, 4);
}

static void buf_z(wt_buf *b, const char *s)
{
    buf_put(b, s, strlen(s) + 1);
}

static void buf_free(wt_buf *b)
{
    free(b->buf);
    b->buf = NULL;
    b->len = b->cap = 0;
}

static unsigned rd_u16(const uint8_t *p)
{
    return p[0] | (p[1] << 8);
}

static uint32_t rd_u32(const uint8_t *p)
{
    return p[0] | (p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* ----- Saving. */

static bool text_markers_valid(const uint8_t *pay, size_t len, bool *has_font);

static void put_chunk(wt_buf *file, const char tag[4], const wt_buf *payload)
{
    buf_put(file, tag, 4);
    buf_u32(file, (uint32_t)payload->len);
    buf_put(file, payload->buf, payload->len);
}

bool wt_swd_save(const char *path, const wt_doc *d, const wt_swd_info *info)
{
    wt_buf  file = {0}, chunk = {0};
    FILE   *f = NULL;
    bool     ok = false;
    size_t   ps;
    int      i;
    unsigned version = 1;

    /* A document carrying actual typeface markers is version 2; unmarked documents keep version 1.
     * Parse the markers rather than scanning raw bytes: a size parameter or picture id of 05 is not
     * a typeface marker. Validate before writing so Save never emits a file its own reader rejects. */
    ps = 0;

    while(ps < d->len)
    {
        size_t pe = ps;
        bool   has_font = false;

        while(pe < d->len && d->buf[pe] != 0) pe++;
        if(!text_markers_valid(d->buf + ps, pe - ps, &has_font)) goto done;
        if(has_font) version = 2;
        ps = pe < d->len ? pe + 1 : pe;
    }

    /* The header: the magic, the version and the flags (bit 0: the text is UTF-8). */
    buf_put(&file, "SWD\x1A", 4);
    buf_u16(&file, version);
    buf_u16(&file, 1);

    /* INFO: no title or author yet (the WRITE.INF personalization comes with the dialogs
     *  increment); the datetimes come from the caller, the generator names the program. */
    buf_z(&chunk, "");
    buf_z(&chunk, "");
    buf_u32(&chunk, info->created);
    buf_u32(&chunk, info->modified);
    buf_z(&chunk, "Sapphire Write");
    put_chunk(&file, "INFO", &chunk);

    /* PAGE: the Page Format dialog's fields, the line spacing 1-based as the dialog shows it. */
    chunk.len = 0;
    buf_u8(&chunk, info->page.doc_mode ? 1 : 0);
    buf_u8(&chunk, info->page.pagination ? 1 : 0);
    buf_u8(&chunk, info->page.justification ? 1 : 0);
    buf_u8(&chunk, info->page.line_spacing);
    buf_u16(&chunk, (unsigned)info->page.page_length);
    buf_u16(&chunk, (unsigned)info->page.begins_on);
    buf_u16(&chunk, (unsigned)info->page.ends_on);
    buf_u16(&chunk, (unsigned)info->page.print_margin);
    put_chunk(&file, "PAGE", &chunk);

    /* RULR: the margins and the tab stops in 1/100-inch units, the ruler's own graduation. */
    chunk.len = 0;
    buf_u16(&chunk, (unsigned)info->left);
    buf_u16(&chunk, (unsigned)info->right);
    buf_u16(&chunk, (unsigned)info->tab_count);
    for(i = 0; i < info->tab_count; i++) buf_u16(&chunk, (unsigned)info->tabs[i]);
    put_chunk(&file, "RULR", &chunk);

    /* FONT: the default font's name and em size in pixels. */
    chunk.len = 0;
    buf_z(&chunk, info->font_name);
    buf_u16(&chunk, (unsigned)info->font_size);
    put_chunk(&file, "FONT", &chunk);

    /* TEXT: the model's paragraph payloads verbatim, split at the NUL separators — every span,
     *  the final one even when empty, so the paragraph count survives the round trip. */
    chunk.len = 0;
    ps        = 0;

    for(;;)
    {
        size_t pe = ps;

        while(pe < d->len && d->buf[pe] != 0) pe++;

        if(pe - ps > 0xFFFF)
        {
            chunk.failed = true; /* a paragraph past 64KB does not fit the u16 length */
            break;
        }

        buf_u16(&chunk, (unsigned)(pe - ps));
        buf_put(&chunk, d->buf + ps, pe - ps);

        if(pe >= d->len) break;

        ps = pe + 1;
    }

    put_chunk(&file, "TEXT", &chunk);

    /* IMGS: the embedded pictures (D514), each with the id its anchors reference, its dimensions,
     *  its source's name and path for the graphics-off note, and its 1-bit rows. */
    unsigned used = 0;

    for(i = 0; i < d->pic_count; i++)
        if(wt_doc_picture_used(d, d->pics[i].id)) used++;

    /* Only the pictures the text's anchors reference: one deleted from the text is not saved. */
    if(used > 0)
    {
        chunk.len = 0;
        buf_u16(&chunk, used);

        for(i = 0; i < d->pic_count; i++)
        {
            const wt_picture *pic = &d->pics[i];

            if(!wt_doc_picture_used(d, pic->id)) continue;

            size_t plane = (size_t)((pic->w + 7) / 8) * (size_t)pic->h;
            size_t nl = strlen(pic->name), sl = strlen(pic->source);

            if(nl > 255) nl = 255;
            if(sl > 255) sl = 255;

            buf_u16(&chunk, pic->id);
            buf_u16(&chunk, (unsigned)pic->w);
            buf_u16(&chunk, (unsigned)pic->h);
            buf_u8(&chunk, (unsigned)nl);
            buf_put(&chunk, pic->name, nl);
            buf_u8(&chunk, (unsigned)sl);
            buf_put(&chunk, pic->source, sl);
            buf_u32(&chunk, (uint32_t)plane);
            buf_put(&chunk, pic->rows, plane);
        }

        put_chunk(&file, "IMGS", &chunk);
    }

    if(file.failed || chunk.failed) goto done;

    f = fopen(path, "wb");

    if(!f) goto done;

    if(file.len && fwrite(file.buf, 1, file.len, f) != file.len) goto done;

    if(fclose(f) != 0)
    {
        f = NULL;
        goto done;
    }

    f  = NULL;
    ok = true;

done:
    if(f) fclose(f);

    buf_free(&file);
    buf_free(&chunk);
    return ok;
}

/* ----- Loading. */

/** Parses an IMGS chunk's payload into @p d's picture store (D514). Each entry: the id its
 *  anchors reference, the dimensions, the source's name and path, and the 1-bit rows. Returns
 *  false on any format error. */
static bool parse_imgs(wt_doc *d, const uint8_t *pay, uint32_t len)
{
    size_t   q = 0;
    unsigned count, e;

    if(len < 2) return false;

    count = rd_u16(pay);
    q     = 2;

    for(e = 0; e < count; e++)
    {
        uint16_t id, w, h;
        unsigned nl, sl;
        uint32_t plane;
        char     name[64], source[128];

        if(q + 6 > len) return false;

        id = (uint16_t)rd_u16(pay + q);
        w  = (uint16_t)rd_u16(pay + q + 2);
        h  = (uint16_t)rd_u16(pay + q + 4);
        q += 6;

        if(q + 1 > len) return false;
        nl = pay[q]; q += 1;
        if(nl > sizeof(name) - 1) nl = sizeof(name) - 1;
        if(q + nl > len) return false;
        memcpy(name, pay + q, nl);
        name[nl] = 0;
        q += nl;

        if(q + 1 > len) return false;
        sl = pay[q]; q += 1;
        if(sl > sizeof(source) - 1) sl = sizeof(source) - 1;
        if(q + sl > len) return false;
        memcpy(source, pay + q, sl);
        source[sl] = 0;
        q += sl;

        if(q + 4 > len) return false;
        plane = rd_u32(pay + q);
        q += 4;

        if(!id || !w || !h || plane != (uint32_t)(((w + 7) / 8) * (uint32_t)h)) return false;
        if(q + plane > len) return false;

        if(wt_doc_picture_add(d, id, w, h, name, source, pay + q)) return false;
        q += plane;
    }

    return true;
}

/** Validates one TEXT paragraph payload and reports whether it carries a real typeface marker.
 *  Fixed-size markers must be complete, no marker may contain the paragraph's NUL, and typeface
 *  names must be complete printable ASCII. Other markers keep the model's bounded walking. */
static bool text_markers_valid(const uint8_t *pay, size_t len, bool *has_font)
{
    size_t p = 0;

    *has_font = false;

    while(p < len)
    {
        uint8_t b = pay[p];

        if(!b) return false;

        if(b == WT_MARK_FONT)
        {
            size_t nl, i;

            if(p + 1 >= len) return false;
            nl = pay[p + 1];

            if(nl == WT_FONT_DEFAULT)
            {
                *has_font = true;
                p += 2;
                continue;
            }

            if(!nl || nl > WT_FONT_NAME_MAX || p + 2 + nl > len) return false;

            for(i = 0; i < nl; i++)
                if(pay[p + 2 + i] < 0x20 || pay[p + 2 + i] > 0x7E) return false;

            *has_font = true;
            p += 2 + nl;
            continue;
        }

        if(b < 0x20)
        {
            size_t ml = wt_marker_len(pay + p, len - p);

            if(!ml) return false;
            if((b == WT_MARK_ATTR || b == WT_MARK_SIZE || b == WT_MARK_PICTURE) && ml != 2)
                return false;
            if(b == WT_MARK_COMMAND && ml < 2) return false;

            for(size_t i = 0; i < ml; i++)
                if(!pay[p + i]) return false;

            p += ml;
        }
        else
            p += wt_utf8_decode(pay + p, len - p, &(uint32_t){0});
    }

    return true;
}

bool wt_swd_load(const char *path, wt_doc *d, wt_swd_info *info)
{
    FILE    *f = NULL;
    long     size;
    uint8_t *data = NULL;
    wt_buf   stream = {0};
    wt_fmt   fmt;
    wt_doc   pics;          /* the IMGS pictures, until the text is in (D514) */
    const uint8_t *imgs = NULL;
    uint32_t imgs_len = 0;
    size_t   p;
    bool     ok = false;
    int      i;
    unsigned version;

    wt_doc_init(&pics);

    f = fopen(path, "rb");

    if(!f) return false;

    if(fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) goto done;

    data = malloc(size ? (size_t)size : 1);

    if(!data) goto done;

    if(size && fread(data, 1, (size_t)size, f) != (size_t)size) goto done;

    if(size < 8 || memcmp(data, "SWD\x1A", 4) != 0) goto done;

    version = rd_u16(data + 4);
    if(version != 1 && version != 2) goto done;

    /* The defaults for what the file does not carry: the WRITE.FMT template's, as a
     *  companion-less .DOC gets, with the columns converted to 1/100 inch. */
    wt_fmt_defaults(&fmt);
    memset(info, 0, sizeof(*info));
    info->page = fmt.page;
    info->left = fmt.left_col > 0 ? (fmt.left_col - 1) * 10 : 0;
    info->right = fmt.right_col > 0 ? (fmt.right_col - 1) * 10 : 0;
    info->tab_count = fmt.tab_count < WT_FMT_MAX_STOPS ? fmt.tab_count : WT_FMT_MAX_STOPS;

    for(i = 0; i < info->tab_count; i++) info->tabs[i] = (fmt.tab_cols[i] - 1) * 10;

    snprintf(info->font_name, sizeof(info->font_name), "ARIMO.TTF");
    info->font_size = 12;

    p = 8;

    while(p + 8 <= (size_t)size)
    {
        const uint8_t *tag = data + p;
        uint32_t       len = rd_u32(data + p + 4);
        const uint8_t *pay;

        p += 8;

        if(p + len > (size_t)size) goto done; /* a truncated chunk */

        pay = data + p;

        if(memcmp(tag, "INFO", 4) == 0 && len >= 4)
        {
            /* title z, author z, created u32, modified u32, generator z: only the datetimes are
             *  read so far. */
            size_t q = 0;

            while(q < len && pay[q]) q++;
            if(q < len) q++;
            while(q < len && pay[q]) q++;
            if(q < len) q++;

            if(q + 8 <= len)
            {
                info->created  = rd_u32(pay + q);
                info->modified = rd_u32(pay + q + 4);
            }
        }
        else if(memcmp(tag, "PAGE", 4) == 0 && len >= 12)
        {
            info->page.doc_mode      = pay[0] != 0;
            info->page.pagination    = pay[1] != 0;
            info->page.justification = pay[2] != 0;
            info->page.line_spacing  = pay[3];
            info->page.page_length   = (int)rd_u16(pay + 4);
            info->page.begins_on     = (int)rd_u16(pay + 6);
            info->page.ends_on       = (int)rd_u16(pay + 8);
            info->page.print_margin  = (int)rd_u16(pay + 10);
        }
        else if(memcmp(tag, "RULR", 4) == 0 && len >= 6)
        {
            unsigned count = rd_u16(pay + 4);
            unsigned avail = (len - 6) / 2;

            if(count > avail) count = avail;
            if(count > WT_FMT_MAX_STOPS) count = WT_FMT_MAX_STOPS;

            info->left  = (int)rd_u16(pay);
            info->right = (int)rd_u16(pay + 2);
            info->tab_count = (int)count;

            for(i = 0; i < (int)count; i++) info->tabs[i] = (int)rd_u16(pay + 6 + 2 * i);
        }
        else if(memcmp(tag, "FONT", 4) == 0)
        {
            size_t nl = 0;

            while(nl < len && pay[nl]) nl++;

            if(nl < len)
            {
                size_t copy = nl < sizeof(info->font_name) - 1 ? nl : sizeof(info->font_name) - 1;

                memcpy(info->font_name, pay, copy);
                info->font_name[copy] = '\0';

                if(nl + 3 <= len) info->font_size = (int)rd_u16(pay + nl + 1);
            }
        }
        else if(memcmp(tag, "TEXT", 4) == 0)
        {
            size_t tp   = 0;
            int    para = 0;

            while(tp + 2 <= len)
            {
                unsigned plen = rd_u16(pay + tp);
                tp += 2;

                if(tp + plen > len) goto done; /* a truncated paragraph */

                {
                    bool has_font = false;

                    if(!text_markers_valid(pay + tp, plen, &has_font)) goto done;
                    if(version == 1 && has_font) goto done; /* typeface markers are version 2 */
                }

                /* The payloads are joined with the model's NUL separators, one between each
                 *  pair, so a saved document reads back byte for byte. */
                if(para > 0) buf_u8(&stream, 0);

                buf_put(&stream, pay + tp, plen);
                tp += plen;
                para++;
            }

            if(tp != len) goto done; /* trailing bytes that form no paragraph */
        }
        else if(memcmp(tag, "IMGS", 4) == 0)
        {
            /* Parsed after the text is in: replacing the document drops its pictures (D514). */
            imgs     = pay;
            imgs_len = len;
        }
        /* Unknown tags are skipped, so later versions extend without breaking this reader. */

        p += len;
    }

    if(stream.failed) goto done;

    if(!stream.buf)
    {
        stream.buf = malloc(1);
        if(!stream.buf) goto done;
    }

    if(imgs && !parse_imgs(&pics, imgs, imgs_len)) goto done;

    wt_doc_set_bytes(d, stream.buf, stream.len, path);
    stream.buf = NULL; /* ownership moved to the document */

    /* The pictures move over the text's replacement (D514). */
    d->pics      = pics.pics;
    d->pic_count = pics.pic_count;
    d->pics_cap  = pics.pics_cap;
    pics.pics    = NULL;
    pics.pic_count = pics.pics_cap = 0;
    d->pics_gen++;
    d->layout_dirty = true;

    ok = true;

done:
    if(f) fclose(f);

    free(data);
    buf_free(&stream);
    wt_doc_free(&pics);
    return ok;
}