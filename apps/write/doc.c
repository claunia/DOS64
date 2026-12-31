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
 * @file doc.c
 * @brief WRITE.APP's document model: the .SWD format natively in memory; see doc.h and D494.
 */

#include "doc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WT_DOC_GROW 4096

void wt_doc_init(wt_doc *d)
{
    memset(d, 0, sizeof(*d));
    d->sel_anchor   = WT_SEL_NONE;
    d->layout_dirty = true;
    d->line_h       = 16;
}

/** Drops the embedded pictures, bumping the generation so the app's upload cache follows (D514). */
static void pictures_clear(wt_doc *d)
{
    for(int i = 0; i < d->pic_count; i++) free(d->pics[i].rows);

    free(d->pics);
    d->pics               = NULL;
    d->pic_count          = 0;
    d->pics_cap           = 0;
    d->pics_gen++;
}

void wt_doc_free(wt_doc *d)
{
    pictures_clear(d);
    free(d->buf);
    free(d->lines);
    free(d->pg_block);
    wt_doc_init(d);
}

static bool wt_doc_reserve(wt_doc *d, size_t need)
{
    if(need <= d->cap) return true;

    size_t  cap = d->cap ? d->cap : WT_DOC_GROW;
    uint8_t *nb;

    while(cap < need) cap += WT_DOC_GROW;

    nb = realloc(d->buf, cap);

    if(!nb) return false;

    d->buf = nb;
    d->cap = cap;
    return true;
}

void wt_doc_set_bytes(wt_doc *d, uint8_t *data, size_t len, const char *path)
{
    pictures_clear(d);
    free(d->buf);
    d->buf = data;
    d->len = len;
    d->cap = len ? len : 1;

    snprintf(d->path, sizeof(d->path), "%s", path);

    d->cursor = 0;
    d->top    = 0;
    wt_doc_sel_clear(d);
    d->edit_gen++;
    d->layout_dirty = true;
}

void wt_doc_clear(wt_doc *d)
{
    pictures_clear(d);
    d->len    = 0;
    d->cursor = 0;
    d->top    = 0;
    d->path[0] = '\0';
    wt_doc_sel_clear(d);
    d->edit_gen++;
    d->layout_dirty = true;
}

/* ----- UTF-8, the markers and CP437. ----- */

size_t wt_utf8_decode(const uint8_t *s, size_t n, uint32_t *cp)
{
    uint8_t b;

    if(!n)
    {
        *cp = '?';
        return 0;
    }

    b = s[0];

    if(b < 0x80)
    {
        *cp = b;
        return 1;
    }

    if((b & 0xE0) == 0xC0 && n >= 2 && (s[1] & 0xC0) == 0x80)
    {
        *cp = ((uint32_t)(b & 0x1F) << 6) | (s[1] & 0x3F);
        return 2;
    }

    if((b & 0xF0) == 0xE0 && n >= 3 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80)
    {
        *cp = ((uint32_t)(b & 0x0F) << 12) | ((uint32_t)(s[1] & 0x3F) << 6) | (s[2] & 0x3F);
        return 3;
    }

    if((b & 0xF8) == 0xF0 && n >= 4 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 &&
       (s[3] & 0xC0) == 0x80)
    {
        *cp = ((uint32_t)(b & 0x07) << 18) | ((uint32_t)(s[1] & 0x3F) << 12) |
              ((uint32_t)(s[2] & 0x3F) << 6) | (s[3] & 0x3F);
        return 4;
    }

    *cp = '?';
    return 1;
}

size_t wt_utf8_encode(uint32_t cp, char out[4])
{
    if(cp < 0x80)
    {
        out[0] = (char)cp;
        return 1;
    }

    if(cp < 0x800)
    {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }

    if(cp < 0x10000)
    {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }

    out[0] = '?';
    return 1;
}

size_t wt_marker_len(const uint8_t *p, size_t n)
{
    uint8_t b;

    if(!n) return 0;

    b = p[0];

    if(b >= 0x20) return 0;

    switch(b)
    {
        case WT_MARK_ATTR:
        case WT_MARK_SIZE:
        case WT_MARK_PICTURE:
            /* A zero parameter is not a marker byte: it is the paragraph separator. Valid sizes
             * use WT_SIZE_DEFAULT, attribute numbers and picture ids are nonzero. */
            return n >= 2 && p[1] != 0 ? 2 : 1;
        case WT_MARK_FONT:
        {
            size_t i;

            if(n < 2) return n;
            if(p[1] == WT_FONT_DEFAULT) return 2;
            if(!p[1]) return 1; /* a corrupt empty name: the NUL ends the paragraph anyway */

            /* A truncated name ends at the paragraph's NUL, never in the following paragraph. */
            for(i = 2; i < n && i < (size_t)p[1] + 2; i++)
                if(!p[i]) return i;

            return n >= (size_t)p[1] + 2 ? (size_t)p[1] + 2 : n;
        }
        case WT_MARK_COMMAND:
        {
            /* 02 <cmd> [z]: the command byte, then the text for the header, footer and comment. */
            size_t len = 2;

            if(n < 2) return n;

            if(p[1] >= 2 && p[1] <= 4)
            {
                while(len < n && p[len]) len++;
                if(len < n) len++;
            }

            return len;
        }
        default: return 1; /* the tab and any other control byte */
    }
}

size_t wt_font_marker(const uint8_t *p, size_t n, const char **name)
{
    *name = NULL;

    if(n < 2 || p[0] != WT_MARK_FONT) return 0;
    if(p[1] == WT_FONT_DEFAULT || !p[1] || n < (size_t)p[1] + 2) return 0;

    *name = (const char *)p + 2;
    return p[1];
}

unsigned wt_attr_bit(unsigned attr_num)
{
    switch(attr_num)
    {
        case 1: return WT_ATTR_BOLD;
        case 2: return WT_ATTR_ITALIC;
        case 3: return WT_ATTR_UNDERLINE;
        default: return 0;
    }
}

unsigned wt_attr_num(unsigned bit)
{
    switch(bit)
    {
        case WT_ATTR_BOLD:      return 1;
        case WT_ATTR_ITALIC:    return 2;
        case WT_ATTR_UNDERLINE: return 3;
        default:               return 0;
    }
}

/** CP437's high half, as Unicode code points, for the .DOC importer and the keyboard mapping. */
static const uint16_t cp437_high[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7,
    0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9,
    0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA,
    0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
    0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F,
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B,
    0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4,
    0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248,
    0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0,
};

size_t wt_cp437_to_utf8(uint8_t b, char out[4])
{
    return wt_utf8_encode(b < 0x80 ? b : cp437_high[b - 0x80], out);
}

/* ----- Paragraphs and the cursor's boundaries. ----- */

/** The start of the paragraph holding off: the offset after the previous NUL, or 0. An offset at
 *  a NUL belongs to the paragraph it ends. */
static size_t para_start(const wt_doc *d, size_t off)
{
    size_t p = off > d->len ? d->len : off;

    while(p > 0 && d->buf[p - 1] != 0) p--;

    return p;
}

/** The next cursor boundary at or after p: past a NUL, or past the next cluster (its marker run
 *  and its UTF-8 character). In symbols mode every byte is a cell, so every position is one. */
static size_t next_boundary(const wt_doc *d, size_t p)
{
    if(p >= d->len) return d->len;

    if(d->symbols) return p + 1;

    if(d->buf[p] == 0) return p + 1;

    while(p < d->len && d->buf[p] != 0 && d->buf[p] < 0x20) p += wt_marker_len(d->buf + p, d->len - p);

    if(p < d->len && d->buf[p] != 0)
    {
        uint32_t cp;
        p += wt_utf8_decode(d->buf + p, d->len - p, &cp);
    }

    return p;
}

/** The cursor boundary before off, walking the boundaries from the paragraph's start. */
static size_t prev_boundary(const wt_doc *d, size_t off)
{
    size_t p, prev;

    if(d->symbols) return off > 0 ? off - 1 : 0;

    /* At a paragraph's start, the previous boundary is the NUL itself: the previous paragraph's
     *  end. */
    if(off > 0 && d->buf[off - 1] == 0) return off - 1;

    p    = para_start(d, off);
    prev = p;

    while(p < off)
    {
        size_t next = next_boundary(d, p);

        if(next >= off) break;

        prev = next;
        p    = next;
    }

    return prev;
}

/** Snaps an offset back to a cluster boundary: never inside a UTF-8 sequence or a marker. */
static size_t normalize_offset(const wt_doc *d, size_t off)
{
    size_t p, prev;

    if(d->symbols) return off > d->len ? d->len : off;
    if(off > d->len) off = d->len;

    p    = para_start(d, off);
    prev = p;

    while(p < off)
    {
        size_t next = next_boundary(d, p);

        if(next > off) return prev;

        prev = next;
        p    = next;
    }

    return off;
}

/** Snaps the cursor back to a boundary: never inside a UTF-8 sequence or a marker. */
static void wt_normalize(wt_doc *d)
{
    if(!d->symbols) d->cursor = normalize_offset(d, d->cursor);
}

/* ----- The layout: the display lines at the current width. ----- */

/** The vertical metrics of an em size, with the uniform fallback when the app gave no callback. */
static wt_metrics metrics_of(const wt_doc *d, unsigned size, const char *font, size_t font_len)
{
    wt_metrics m;

    if(d->style_metrics) return d->style_metrics(size, font, font_len, d->style_metrics_ctx);
    if(d->size_metrics) return d->size_metrics(size, d->size_metrics_ctx);

    m.line_h     = d->line_h > 0 ? d->line_h : 16;
    m.ascent     = m.line_h;
    m.ink_bottom = m.line_h;
    return m;
}

/** A display line's vertical metrics: the maxima over its characters' complete styles, so mixed
 *  families and sizes share the tallest line and baseline. The style state is the paragraph's
 *  markers applied from its start; a line never crosses a paragraph end, and symbols mode keeps
 *  the default metrics. */
static void line_metrics(const wt_doc *d, size_t start, size_t end, wt_line *ln)
{
    wt_metrics  m = metrics_of(d, 0, NULL, 0);
    int         max_h = m.line_h, max_asc = m.ascent, max_ink = m.ink_bottom - m.ascent;

    if(!d->symbols && start < end)
    {
        unsigned    cur_size = wt_size_at(d, start), last_size = 0xFFFFFFFFu;
        const char *cur_font = NULL, *last_font = NULL;
        size_t      cur_font_len = wt_font_at(d, start, &cur_font), last_font_len = 0;
        size_t      p = start;

        while(p < end)
        {
            uint8_t b = d->buf[p];

            if(b == 0) break;

            if(b < 0x20)
            {
                if(b == WT_MARK_SIZE && p + 1 < end) cur_size = wt_size_decode(d->buf[p + 1]);
                else if(b == WT_MARK_FONT && p + 1 < end)
                    cur_font_len = wt_font_marker(d->buf + p, end - p, &cur_font);
                p += wt_marker_len(d->buf + p, end - p);
                continue;
            }

            if(cur_size != last_size || cur_font_len != last_font_len ||
               (cur_font_len && memcmp(cur_font, last_font, cur_font_len) != 0))
            {
                m = metrics_of(d, cur_size, cur_font, cur_font_len);

                if(m.line_h > max_h) max_h = m.line_h;
                if(m.ascent > max_asc) max_asc = m.ascent;
                if(m.ink_bottom - m.ascent > max_ink) max_ink = m.ink_bottom - m.ascent;

                last_size     = cur_size;
                last_font     = cur_font;
                last_font_len = cur_font_len;
            }

            p += wt_utf8_decode(d->buf + p, end - p, &(uint32_t){0});
        }
    }

    ln->height     = max_h;
    ln->baseline   = max_asc;
    ln->ink_bottom = max_asc + max_ink;
}

static bool add_line(wt_doc *d, size_t start, size_t end)
{
    if(d->line_count >= d->lines_cap)
    {
        int      cap = d->lines_cap ? d->lines_cap * 2 : 64;
        wt_line *nl = realloc(d->lines, (size_t)cap * sizeof(*nl));

        if(!nl) return false;

        d->lines     = nl;
        d->lines_cap = cap;
    }

    d->lines[d->line_count].start    = start;
    d->lines[d->line_count].end      = end;
    d->lines[d->line_count].pic_cont = false;
    line_metrics(d, start, end, &d->lines[d->line_count]);
    d->line_count++;
    return true;
}

/** One character's display width at the em size governing it: the app's advance, or one unit a
 *  character without one. */
static int char_advance_of(const wt_doc *d, size_t p, size_t len, unsigned size,
                           const char *font, size_t font_len)
{
    if(d->advance_style) return d->advance_style(d->buf + p, len, size, font, font_len, d->advance_style_ctx);
    if(d->advance) return d->advance(d->buf + p, len, size, d->advance_ctx);

    return 1;
}

/** Lays out one paragraph's payload [ps, pe) at the width: greedily at the last space before it,
 *  the wrap point's space consumed by the break, hard at the width when no space fits — as the
 *  original's REFORM module splits, but computed here instead of rewritten into the bytes. */
static void layout_paragraph(wt_doc *d, size_t ps, size_t pe, int width)
{
    size_t i = ps;

    for(;;)
    {
        int         acc = 0;
        size_t      sp = SIZE_MAX, k = i;
        bool        at_picture = false;
        unsigned    cur = d->symbols ? 0 : wt_size_at(d, i);
        const char *cur_font = NULL;
        size_t      cur_font_len = d->symbols ? 0 : wt_font_at(d, i, &cur_font);

        /* A picture anchor at the line's start takes its own lines (D514): as many display lines
           as its height needs at the current line height, the first holding the marker, the rest
           its continuations — the original reserves whole lines for a picture too. */
        if(!d->symbols && i < pe && d->buf[i] == WT_MARK_PICTURE)
        {
            size_t  alen = wt_marker_len(d->buf + i, pe - i);
            uint16_t id  = alen >= 2 ? d->buf[i + 1] : 0;
            int     n    = wt_doc_picture_lines(d, id);

            add_line(d, i, i + alen);

            for(int j = 1; j < n; j++)
            {
                add_line(d, i + alen, i + alen);
                d->lines[d->line_count - 1].pic_cont = true;
            }

            i += alen;

            if(i >= pe) break;

            continue;
        }

        while(k < pe)
        {
            uint8_t b = d->buf[k];
            size_t  clen;
            int     w;

            if(!d->symbols && b < 0x20)
            {
                if(b == WT_MARK_PICTURE && k > i)
                {
                    at_picture = true; /* the anchor starts its own lines */
                    break;
                }
                if(b == WT_MARK_SIZE && k + 1 < pe) cur = wt_size_decode(d->buf[k + 1]);
                else if(b == WT_MARK_FONT && k + 1 < pe)
                    cur_font_len = wt_font_marker(d->buf + k, pe - k, &cur_font);
                k += wt_marker_len(d->buf + k, pe - k);
                continue;
            }

            clen = d->symbols ? 1 : wt_utf8_decode(d->buf + k, pe - k, &(uint32_t){0});
            w    = char_advance_of(d, k, clen, cur, cur_font, cur_font_len);

            if(!d->symbols && b == 0x20) sp = k; /* a space at the margin still breaks there */

            if(k > i && acc + w > width) break;

            acc += w;
            k   += clen;
        }

        if(k >= pe)
        {
            add_line(d, i, pe);
            break;
        }

        /* The text before a picture's anchor fits: its line ends at the anchor, not at its last space. */
        if(at_picture)
        {
            add_line(d, i, k);
            i = k;
            continue;
        }

        if(sp != SIZE_MAX && sp >= i)
        {
            add_line(d, i, sp);
            i = sp + 1; /* the wrap point's space is consumed by the break */
        }
        else
        {
            add_line(d, i, k);
            i = k; /* a hard break */
        }
    }
}

/** True when the paragraph [ps, pe) begins with ".." in columns 1 and 2: an embedded command
 *  line, which never wraps and is not counted in the page length (D506). */
static bool is_command_para(const wt_doc *d, size_t ps, size_t pe)
{
    return pe - ps >= 2 && d->buf[ps] == '.' && d->buf[ps + 1] == '.';
}

void wt_doc_layout(wt_doc *d, int width)
{
    size_t ps;

    if(width <= 0) width = 1;

    if(!d->layout_dirty && width == d->layout_width && d->line_h == d->layout_line_h &&
       d->symbols == d->layout_symbols)
        return;

    d->line_count = 0;
    ps            = 0;

    for(;;)
    {
        size_t pe = ps;

        while(pe < d->len && d->buf[pe] != 0) pe++;

        if(is_command_para(d, ps, pe))
            add_line(d, ps, pe); /* a command line stays on one row, clipped at the edge (D506) */
        else
            layout_paragraph(d, ps, pe, width);

        if(pe >= d->len) break;

        ps = pe + 1;
    }

    d->layout_width   = width;
    d->layout_line_h  = d->line_h;
    d->layout_symbols = d->symbols;
    d->layout_dirty   = false;
}

/** Grows the pagination block to hold n lines, carving the four arrays out of it; false when out
 *  of memory, keeping the previous block. */
static bool pg_grow(wt_doc *d, int n)
{
    int    cap;
    size_t bytes;
    void  *nb;

    if(n + 1 <= d->pg_cap) return true;

    cap = d->pg_cap ? d->pg_cap : 128;
    while(cap < n + 1) cap *= 2;

    bytes = ((size_t)cap + 1 + 3 * (size_t)cap) * sizeof(int) + (size_t)cap * sizeof(bool);
    nb    = realloc(d->pg_block, bytes);

    if(!nb) return false;

    d->pg_block = nb;
    d->pg_y     = d->pg_block;
    d->pg_h     = d->pg_y + cap + 1;
    d->pg_page  = d->pg_h + cap;
    d->pg_line  = d->pg_page + cap;
    d->pg_break = (bool *)(d->pg_line + cap);
    d->pg_cap   = cap;
    return true;
}

/** The "..page" command word at the paragraph's start: ".." then "page" case-insensitively, as a
 *  prefix — "..pages" still commands a break, "..p" and ".. page" do not (D506). */
static bool pagecmd_at(const wt_doc *d, size_t ps, size_t pe)
{
    static const char word[] = "page";

    if(pe - ps < 6) return false;

    for(int k = 0; k < 4; k++)
    {
        uint8_t c = d->buf[ps + 2 + k];

        if(c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if(c != (uint8_t)word[k]) return false;
    }

    return true;
}

bool wt_doc_paginate(wt_doc *d, int spacing, int capacity, int leading)
{
    int  n = d->line_count;
    int  y = 0, page = 1, counted = 0;
    bool force = false;

    if(spacing <= 0) spacing = 1;
    if(!pg_grow(d, n)) return false;

    d->pg_slot = (d->line_h > 0 ? d->line_h : 16) * spacing;

    for(int i = 0; i < n; i++)
    {
        wt_line ln = d->lines[i];
        int     lh = ln.height > 0 ? ln.height : (d->line_h > 0 ? d->line_h : 16);
        int     slot = lh * spacing;
        bool    para_start, dotdot = false, pagecmd = false, brk = false;

        /* A line starts its paragraph where the byte before it is the NUL separator. */
        para_start = ln.start == 0 || d->buf[ln.start - 1] == 0;

        if(para_start && is_command_para(d, ln.start, ln.end))
        {
            dotdot  = true;
            pagecmd = pagecmd_at(d, ln.start, ln.end);
        }

        if(capacity > 0 && i > 0 && (force || counted >= capacity))
        {
            page++;
            counted = 0;
            brk     = true;
        }

        force = pagecmd;

        if(brk) y += leading;

        d->pg_y[i]     = y;
        d->pg_h[i]     = slot;
        d->pg_page[i]  = page;
        d->pg_break[i] = brk;
        y             += slot;

        /* The status line's number (D506): a counted line's position within the page, not
         * counting the command lines; a command line's blank (0); a ..page command's the page's
         * capacity, the page being the one the command ends. */
        if(dotdot)
            d->pg_line[i] = pagecmd && capacity > 0 ? capacity : 0;
        else
            d->pg_line[i] = ++counted;
    }

    d->pg_y[n] = y;
    return true;
}

int wt_doc_line_count(const wt_doc *d)
{
    return d->line_count;
}

bool wt_doc_line_at(const wt_doc *d, int idx, wt_line *out)
{
    if(idx < 0 || idx >= d->line_count) return false;

    *out = d->lines[idx];
    return true;
}

int wt_doc_line_of(const wt_doc *d, size_t off, wt_line *out)
{
    int n = 0, end_line = -1;

    if(off > d->len) off = d->len;

    for(n = 0; n < d->line_count; n++)
    {
        if(off >= d->lines[n].start && off < d->lines[n].end)
        {
            *out = d->lines[n];
            return n;
        }

        if(off == d->lines[n].end) end_line = n;
    }

    /* Past every line's end: the last line ending at off (a consumed wrap space or a paragraph
     *  end), or the last line. */
    if(end_line >= 0) n = end_line;
    else if(d->line_count > 0) n = d->line_count - 1;
    else n = 0;

    if(d->line_count > 0) *out = d->lines[n];
    else *out = (wt_line){0, 0, false, 0, 0, 0};

    return n;
}

int wt_doc_col_of(const wt_doc *d, const wt_line *ln, size_t off)
{
    int         col = 0;
    size_t      p;
    unsigned    cur = d->symbols ? 0 : wt_size_at(d, ln->start);
    const char *cur_font = NULL;
    size_t      cur_font_len = d->symbols ? 0 : wt_font_at(d, ln->start, &cur_font);

    if(off > ln->end) off = ln->end;

    p = ln->start;

    while(p < off)
    {
        uint8_t b = d->buf[p];
        size_t  clen;

        if(!d->symbols && b < 0x20)
        {
            if(b == WT_MARK_SIZE && p + 1 < ln->end) cur = wt_size_decode(d->buf[p + 1]);
            else if(b == WT_MARK_FONT && p + 1 < ln->end)
                cur_font_len = wt_font_marker(d->buf + p, ln->end - p, &cur_font);
            p += wt_marker_len(d->buf + p, ln->end - p);
            continue;
        }

        clen = d->symbols ? 1 : wt_utf8_decode(d->buf + p, ln->end - p, &(uint32_t){0});
        col += char_advance_of(d, p, clen, cur, cur_font, cur_font_len);
        p   += clen;
    }

    return col;
}

size_t wt_doc_offset_of(const wt_doc *d, const wt_line *ln, int col)
{
    int         c = 0;
    size_t      p = ln->start;
    unsigned    cur = d->symbols ? 0 : wt_size_at(d, ln->start);
    const char *cur_font = NULL;
    size_t      cur_font_len = d->symbols ? 0 : wt_font_at(d, ln->start, &cur_font);

    if(col < 0) col = 0;

    while(p < ln->end)
    {
        size_t  run = p, clen;
        int     w;

        /* The cluster: its marker run, then its character. The offset returned is the run's
         *  start, a cursor boundary. */
        while(p < ln->end && !d->symbols && d->buf[p] < 0x20)
        {
            if(d->buf[p] == WT_MARK_SIZE && p + 1 < ln->end) cur = wt_size_decode(d->buf[p + 1]);
            else if(d->buf[p] == WT_MARK_FONT && p + 1 < ln->end)
                cur_font_len = wt_font_marker(d->buf + p, ln->end - p, &cur_font);
            p += wt_marker_len(d->buf + p, ln->end - p);
        }

        if(p >= ln->end) break; /* a trailing marker run takes no cell */

        clen = d->symbols ? 1 : wt_utf8_decode(d->buf + p, ln->end - p, &(uint32_t){0});
        w    = char_advance_of(d, p, clen, cur, cur_font, cur_font_len);

        if(c + w > col) return run;

        c += w;
        p += clen;
    }

    return ln->end;
}

/* ----- The search (D507). ----- */

bool wt_doc_find(const wt_doc *d, const uint8_t *term, size_t term_len, size_t off, bool inclusive,
                 size_t *start, size_t *end)
{
    size_t   len = d->len, s0, k, p;
    uint8_t *text;

    if(!term_len || term_len > len) return false;

    /* A match is text only: never a marker's parameter or payload, and never a paragraph separator.
     * The map marks every byte of each UTF-8 character, including its continuation bytes. */
    text = malloc(len ? len : 1);
    if(!text) return false;
    memset(text, 0, len);

    for(p = 0; p < len;)
    {
        uint8_t b = d->buf[p];

        if(b == 0) { p++; continue; }

        if(b < 0x20)
        {
            size_t ml = wt_marker_len(d->buf + p, len - p);
            p += ml ? ml : 1;
            continue;
        }

        {
            size_t clen = wt_utf8_decode(d->buf + p, len - p, &(uint32_t){0});

            for(size_t j = 0; j < clen && p + j < len; j++) text[p + j] = 1;
            p += clen;
        }
    }

    /* The circle's first position: off itself, or the next byte for an exclusive search; past the
     *  end wraps to the start. */
    s0 = inclusive ? off : off + 1;

    if(s0 >= len) s0 = 0;

    for(k = 0; k < len; k++)
    {
        size_t pos = s0 + k, j;

        if(pos >= len) pos -= len; /* s0 < len and k < len, so one subtraction wraps */

        if(pos + term_len > len || !text[pos]) continue;
        if(memcmp(d->buf + pos, term, term_len) != 0) continue;

        for(j = 0; j < term_len; j++) if(!text[pos + j]) break;

        if(j == term_len)
        {
            *start = pos;
            *end   = pos + term_len;
            free(text);
            return true;
        }
    }

    free(text);
    return false;
}

/* ----- Cursor movement. ----- */

size_t wt_doc_left(wt_doc *d)
{
    if(d->cursor > 0) d->cursor = prev_boundary(d, d->cursor);

    wt_normalize(d);
    return d->cursor;
}

size_t wt_doc_right(wt_doc *d)
{
    if(d->cursor < d->len) d->cursor = next_boundary(d, d->cursor);

    wt_normalize(d);
    return d->cursor;
}

static void wt_doc_goto_line(wt_doc *d, int idx)
{
    wt_line ln;
    int     col;

    if(idx < 0) idx = 0;
    if(idx >= d->line_count) idx = d->line_count - 1;
    if(idx < 0) return;

    wt_doc_line_of(d, d->cursor, &ln);
    col = wt_doc_col_of(d, &ln, d->cursor);

    wt_doc_line_at(d, idx, &ln);
    d->cursor = wt_doc_offset_of(d, &ln, col);
    wt_normalize(d);
}

size_t wt_doc_up(wt_doc *d)
{
    wt_line ln;
    int     idx = wt_doc_line_of(d, d->cursor, &ln);

    /* A picture's lines are one: all of them take the cursor to the same place, so Up goes above the first. */
    while(idx > 0 && d->lines[idx].pic_cont) idx--;

    if(idx > 0) wt_doc_goto_line(d, idx - 1);

    return d->cursor;
}

size_t wt_doc_down(wt_doc *d)
{
    wt_line ln;
    int     idx = wt_doc_line_of(d, d->cursor, &ln);

    if(idx + 1 < d->line_count) wt_doc_goto_line(d, idx + 1);

    return d->cursor;
}

size_t wt_doc_line_start(wt_doc *d)
{
    wt_line ln;

    wt_doc_line_of(d, d->cursor, &ln);
    d->cursor = ln.start;
    wt_normalize(d);
    return d->cursor;
}

size_t wt_doc_line_end(wt_doc *d)
{
    wt_line ln;

    wt_doc_line_of(d, d->cursor, &ln);
    d->cursor = ln.end;
    wt_normalize(d);
    return d->cursor;
}

void wt_doc_click(wt_doc *d, int line, int col)
{
    wt_line ln;

    if(!wt_doc_line_at(d, line, &ln)) return;

    d->cursor = wt_doc_offset_of(d, &ln, col);
    wt_normalize(d);
}

/* ----- Editing. ----- */

bool wt_doc_insert(wt_doc *d, const uint8_t *bytes, size_t n)
{
    if(!n) return true;

    if(!wt_doc_reserve(d, d->len + n)) return false;

    memmove(d->buf + d->cursor + n, d->buf + d->cursor, d->len - d->cursor);
    memcpy(d->buf + d->cursor, bytes, n);
    d->len    += n;
    d->cursor += n;

    d->edit_gen++;
    d->layout_dirty = true;
    return true;
}

bool wt_doc_insert_doc(wt_doc *d, const uint8_t *bytes, size_t n)
{
    size_t  c      = d->cursor;
    bool    at_end = c >= d->len || d->buf[c] == 0;
    uint8_t *x;
    size_t  xn;
    bool    ok;

    if(!n) return true; /* an empty document inserts nothing */

    /* Into an empty document the bytes go verbatim. */
    if(!c && !d->len) return wt_doc_insert(d, bytes, n);

    /* At a paragraph's end a separator comes before the bytes (they follow the paragraph
     * whole); elsewhere one comes after (the split paragraph's tail starts its own paragraph
     * past the inserted whole). */
    xn = n + 1;

    if(!(x = malloc(xn))) return false;

    if(at_end)
    {
        x[0] = 0;
        memcpy(x + 1, bytes, n);
    }
    else
    {
        memcpy(x, bytes, n);
        x[n] = 0;
    }

    ok = wt_doc_insert(d, x, xn);

    free(x);

    return ok;
}

/* ----- The embedded pictures (D514). ----- */

int wt_doc_picture_add(wt_doc *d, uint16_t id, int w, int h, const char *name, const char *source,
                       const uint8_t *rows)
{
    size_t     plane;
    wt_picture *p;

    if(!id || id > 255 || w <= 0 || h <= 0 || !rows) return -1;
    if(wt_doc_picture_find(d, id)) return -1;

    plane = (size_t)((w + 7) / 8) * (size_t)h;

    if(d->pic_count >= d->pics_cap)
    {
        int        cap = d->pics_cap ? d->pics_cap * 2 : 8;
        wt_picture *np = realloc(d->pics, (size_t)cap * sizeof(*np));

        if(!np) return -1;

        d->pics     = np;
        d->pics_cap = cap;
    }

    p = &d->pics[d->pic_count];
    memset(p, 0, sizeof(*p));

    p->id = id;
    p->w  = w;
    p->h  = h;
    snprintf(p->name, sizeof(p->name), "%s", name ? name : "");
    snprintf(p->source, sizeof(p->source), "%s", source ? source : "");

    if(!(p->rows = malloc(plane))) return -1;

    memcpy(p->rows, rows, plane);

    d->pic_count++;
    d->pics_gen++;
    d->layout_dirty = true; /* an anchor that referenced the id unknown gains its lines */
    return 0;
}

uint16_t wt_doc_picture_next_id(const wt_doc *d)
{
    /* The lowest id no picture has: those of pictures taken out of the text come back once they are pruned. */
    for(uint16_t id = 1; id <= 255; id++)
        if(!wt_doc_picture_find(d, id)) return id;

    return 256;
}

bool wt_doc_picture_used(const wt_doc *d, uint16_t id)
{
    size_t p = 0;

    while(p < d->len)
    {
        uint8_t b = d->buf[p];

        if(b == 0 || b >= 0x20)
        {
            p++;
            continue;
        }

        size_t ml = wt_marker_len(d->buf + p, d->len - p);

        if(b == WT_MARK_PICTURE && ml >= 2 && d->buf[p + 1] == id) return true;

        p += ml ? ml : 1;
    }

    return false;
}

void wt_doc_pictures_prune(wt_doc *d)
{
    int kept = 0;

    for(int i = 0; i < d->pic_count; i++)
    {
        if(wt_doc_picture_used(d, d->pics[i].id))
            d->pics[kept++] = d->pics[i];
        else
            free(d->pics[i].rows);
    }

    if(kept != d->pic_count)
    {
        d->pic_count = kept;
        d->pics_gen++;
    }
}

const wt_picture *wt_doc_picture_find(const wt_doc *d, uint16_t id)
{
    for(int i = 0; i < d->pic_count; i++)
        if(d->pics[i].id == id) return &d->pics[i];

    return NULL;
}

int wt_doc_picture_lines(const wt_doc *d, uint16_t id)
{
    const wt_picture *p  = wt_doc_picture_find(d, id);
    int               lh = d->line_h > 0 ? d->line_h : 16;
    int               n;

    if(!p) return 1;

    n = (p->h + lh - 1) / lh;
    return n < 1 ? 1 : n;
}

int wt_doc_anchor_line(const wt_doc *d, int idx)
{
    if(d->symbols || idx < 0 || idx >= d->line_count) return -1;

    while(idx > 0 && d->lines[idx].pic_cont) idx--;

    if(d->lines[idx].start < d->lines[idx].end && d->buf[d->lines[idx].start] == WT_MARK_PICTURE)
        return idx;

    return -1;
}

bool wt_doc_insert_picture(wt_doc *d, uint16_t id)
{
    uint8_t m[2];
    size_t  c = d->cursor;
    bool    at_end, at_start;
    uint8_t *x;
    size_t  xn;
    bool    ok;

    if(!id || id > 255) return false;

    m[0] = WT_MARK_PICTURE;
    m[1] = (uint8_t)id;

    if(!d->len) return wt_doc_insert(d, m, 2); /* into an empty document, verbatim */

    at_end   = c >= d->len || d->buf[c] == 0;
    at_start = !at_end && (c == 0 || d->buf[c - 1] == 0);

    /* At the paragraph's start the anchor precedes it, at its end it follows, mid-paragraph it
       splits head and tail — each case with the separators that keep the anchor its own
       paragraph. */
    if(at_start)      xn = 3;
    else if(at_end)   xn = 3;
    else              xn = 4;

    if(!(x = malloc(xn))) return false;

    if(at_start)
    {
        memcpy(x, m, 2);
        x[2] = 0;
    }
    else if(at_end)
    {
        x[0] = 0;
        memcpy(x + 1, m, 2);
    }
    else
    {
        x[0] = 0;
        memcpy(x + 1, m, 2);
        x[3] = 0;
    }

    ok = wt_doc_insert(d, x, xn);

    free(x);

    return ok;
}

static void wt_doc_remove(wt_doc *d, size_t from, size_t to)
{
    if(to <= from || from >= d->len) return;

    if(to > d->len) to = d->len;

    memmove(d->buf + from, d->buf + to, d->len - to);
    d->len -= to - from;

    d->edit_gen++;
    d->layout_dirty = true;
}

static void wt_doc_remove_styled(wt_doc *d, size_t from, size_t to);

void wt_doc_backspace(wt_doc *d)
{
    size_t p;

    if(d->cursor == 0) return;

    if(d->buf[d->cursor - 1] == 0)
    {
        /* At a paragraph's start: join it to the previous one, dropping the NUL. */
        wt_doc_remove(d, d->cursor - 1, d->cursor);
        d->cursor--;
        return;
    }

    p = prev_boundary(d, d->cursor);
    wt_doc_remove_styled(d, p, d->cursor);
    d->cursor = p;
    wt_normalize(d);
}

void wt_doc_delete(wt_doc *d)
{
    size_t p;

    if(d->cursor >= d->len) return;

    if(d->buf[d->cursor] == 0)
    {
        /* At a paragraph's end: join the next one up, dropping the NUL. */
        wt_doc_remove(d, d->cursor, d->cursor + 1);
        return;
    }

    p = next_boundary(d, d->cursor);
    wt_doc_remove_styled(d, d->cursor, p);
    wt_normalize(d);
}

bool wt_doc_replace(wt_doc *d, size_t start, size_t end, const uint8_t *bytes, size_t n)
{
    bool changed;

    if(start > d->len) start = d->len;
    if(end > d->len) end = d->len;
    if(end < start) end = start;

    changed = n != end - start || (n && memcmp(d->buf + start, bytes, n) != 0);

    if(!wt_doc_reserve(d, d->len - (end - start) + n)) return false;

    memmove(d->buf + start + n, d->buf + end, d->len - end);
    memcpy(d->buf + start, bytes, n);
    d->len    = d->len - (end - start) + n;
    d->cursor = start + n;

    if(changed) d->edit_gen++;
    d->layout_dirty = true;
    return true;
}

/* ----- The line commands (D510). ----- */

/** The paragraph span holding off: [ps, pe), pe the NUL at the paragraph's end or d->len. */
static void para_span(const wt_doc *d, size_t off, size_t *ps, size_t *pe)
{
    *ps = para_start(d, off);
    *pe = *ps;

    while(*pe < d->len && d->buf[*pe] != 0) (*pe)++;
}

/** Insert Line (Alt+F3): a blank line above the cursor's display line, as the original inserts at
 *  the cursor line (its tutorial: "a blank is inserted at the cursor line"). The original's bytes
 *  hold display lines joined by hard breaks; this model's paragraphs are logical and never
 *  pre-wrapped (D494), so the blank line is a new empty paragraph — one NUL at the line's start
 *  when the cursor is on the paragraph's first line, two when it is mid-paragraph (the first
 *  closes the lines above, the second the blank one). The cursor moves onto the blank line; the
 *  original keeps its column on the still-empty line, which a byte-offset cursor cannot
 *  represent — a departure of the logical-paragraph model, recorded in ARCHITECTURE.md. */
bool wt_doc_insert_line(wt_doc *d)
{
    wt_line  ln;
    size_t   ps, pe, x, n;
    uint8_t  nul[2] = {0, 0};

    wt_doc_line_of(d, d->cursor, &ln);
    para_span(d, d->cursor, &ps, &pe);

    x = ln.start;
    n = x == ps ? 1 : 2;

    if(!wt_doc_replace(d, x, x, nul, n)) return false;

    d->cursor = n == 1 ? x : x + 1; /* the NUL ending the new blank paragraph */
    wt_normalize(d);
    return true;
}

/** Center Line (Alt+F9): the cursor's display line centered between the margins with literal
 *  leading spaces, as the original does — the line's leading spaces stripped and @p spaces put in
 *  their place, the caller having counted them from the line's measured width against the wrap
 *  width. The cursor is left on the line's first text cluster; the caller moves it down one
 *  display line once the layout is rebuilt, as the original's cursor steps down after centering.
 *  A wrapped (non-first) display line's spaces are mid-paragraph text in this model, so the next
 *  layout re-flows them where the original's stored display lines keep still — the same
 *  logical-paragraph departure. */
bool wt_doc_center_line(wt_doc *d, size_t spaces)
{
    wt_line ln;
    size_t  p, left;

    wt_doc_line_of(d, d->cursor, &ln);

    /* Strip the line's leading spaces. */
    p = ln.start;

    while(p < ln.end && d->buf[p] == 0x20) p++;

    if(p > ln.start) wt_doc_remove(d, ln.start, p);

    /* Put the centering spaces in, in chunks. */
    left = spaces;

    while(left)
    {
        uint8_t buf[32];
        size_t  n = left < sizeof(buf) ? left : sizeof(buf);

        memset(buf, 0x20, n);

        if(!wt_doc_replace(d, ln.start, ln.start, buf, n)) return false;

        left -= n;
    }

    d->cursor = ln.start + spaces; /* the line's first text cluster */
    wt_normalize(d);
    return true;
}

/** Delete Line (Ctrl+F4): the cursor's whole display line removed with its break, as the original
 *  deletes the line the cursor is on (its tutorial contrasts it with the Delete command, which
 *  deletes the selected block). A mid-paragraph line goes with the wrap space that broke it off; a
 *  paragraph-final line with the wrap space before it, the paragraph end staying — the original
 *  merges the paragraphs over a hard break this model does not have, so they stay separate, the
 *  visual match recorded in ARCHITECTURE.md; the paragraph's only line takes the whole paragraph.
 *  The cursor stays on the line number, the next line moved up into it. */
void wt_doc_delete_line(wt_doc *d)
{
    wt_line ln;
    size_t  ps, pe;
    int     idx    = wt_doc_line_of(d, d->cursor, &ln);
    int     anchor = wt_doc_anchor_line(d, idx);

    /* A picture's lines are one: its anchor's line is deleted. */
    if(anchor >= 0) ln = d->lines[anchor];

    para_span(d, d->cursor, &ps, &pe);

    if(ln.start == ps && ln.end == pe)
    {
        /* The paragraph's only line: the whole paragraph. */
        if(pe < d->len) wt_doc_remove(d, ps, pe + 1);
        else if(ps > 0) wt_doc_remove(d, ps - 1, pe);
        else wt_doc_remove(d, ps, pe);
    }
    else if(ln.end == pe)
    {
        /* The paragraph's last display line: its text and the wrap space that broke it off. */
        size_t from = ln.start;

        if(from > ps && d->buf[from - 1] == 0x20) from--;
        wt_doc_remove(d, from, pe);
    }
    else
    {
        /* A mid-paragraph display line: its text and the wrap space that broke it off. */
        size_t to = ln.end;

        if(to < pe && d->buf[to] == 0x20) to++;
        wt_doc_remove(d, ln.start, to);
    }

    d->cursor = ln.start;
    wt_normalize(d);
}

/** Delete word (F4): from the cursor through the end of the current word — the next one when the
 *  cursor rests on a space — plus one trailing space, as the original deletes up to the start of
 *  the following word (proven at four cursor positions). Never crosses the paragraph's end; the
 *  markers inside the range go with it, as the original's zero-width symbols do. */
void wt_doc_delete_word(wt_doc *d)
{
    size_t p = d->cursor, start = p;

    if(p >= d->len || d->buf[p] == 0) return;

    if(d->buf[p] == 0x20)
        while(p < d->len && d->buf[p] == 0x20) p++;

    while(p < d->len && d->buf[p] != 0 && d->buf[p] != 0x20) p++;

    if(p < d->len && d->buf[p] == 0x20) p++;

    wt_doc_remove_styled(d, start, p);
    d->cursor = start;
    wt_normalize(d);
}

/** Delete rest of line (Alt+F4): from the cursor through the end of the display line's content,
 *  as the original deletes the remainder of the line. At the line's start the whole line goes
 *  with its break, as the original removes it there — the same as Delete Line. The paragraph
 *  separator stays: the original's deleted paragraph mark merges the paragraphs over a hard
 *  break this model does not have, so the paragraphs stay separate — the departure recorded in
 *  ARCHITECTURE.md. */
void wt_doc_delete_rest_of_line(wt_doc *d)
{
    wt_line ln;

    wt_doc_line_of(d, d->cursor, &ln);

    if(wt_doc_col_of(d, &ln, d->cursor) == 0)
    {
        wt_doc_delete_line(d);
        return;
    }

    wt_doc_remove(d, d->cursor, ln.end);
    wt_normalize(d);
}

/* ----- The attribute state and its rewriting. ----- */

unsigned wt_attr_state_at(const wt_doc *d, size_t off)
{
    unsigned state = 0;
    size_t   p = para_start(d, off);

    if(off > d->len) off = d->len;

    while(p < off)
    {
        uint8_t b = d->buf[p];

        if(b == 0)
        {
            state = 0; /* the state starts at zero at each paragraph */
            p++;
            continue;
        }

        if(b == WT_MARK_ATTR && p + 1 < off)
        {
            unsigned m   = d->buf[p + 1];
            unsigned bit = wt_attr_bit(m & 0x7F);

            if(bit)
            {
                if(m & 0x80) state |= bit;
                else         state &= ~bit;
            }

            p += 2;
            continue;
        }

        if(b < 0x20)
        {
            p += wt_marker_len(d->buf + p, off - p);
            continue;
        }

        {
            uint32_t cp;
            p += wt_utf8_decode(d->buf + p, off - p, &cp);
        }
    }

    return state;
}

/** The em size a size marker's parameter byte encodes: WT_SIZE_DEFAULT reads as 0, the document's
 *  default; any other byte is the em size itself (a corrupt 0 reads as the default too). */
unsigned wt_size_decode(uint8_t byte)
{
    return byte == WT_SIZE_DEFAULT ? 0u : byte;
}

/** The em size in pixels governing the byte at off: the size markers before off applied from the
 *  paragraph's start, where the size is the document's default (returned as 0). */
unsigned wt_size_at(const wt_doc *d, size_t off)
{
    unsigned size = 0;
    size_t   p = para_start(d, off);

    if(off > d->len) off = d->len;

    while(p < off)
    {
        uint8_t b = d->buf[p];

        if(b == 0)
        {
            size = 0; /* the size starts at the default at each paragraph */
            p++;
            continue;
        }

        if(b == WT_MARK_SIZE && p + 1 < off)
        {
            size = wt_size_decode(d->buf[p + 1]);
            p += 2;
            continue;
        }

        if(b < 0x20)
        {
            p += wt_marker_len(d->buf + p, off - p);
            continue;
        }

        {
            uint32_t cp;
            p += wt_utf8_decode(d->buf + p, off - p, &cp);
        }
    }

    return size;
}

/** True when the marker at p sets an attribute of the checked bits. */
static bool is_checked_marker(const wt_doc *d, size_t p, size_t end, unsigned check_mask)
{
    return p + 1 < end && d->buf[p] == WT_MARK_ATTR && (wt_attr_bit(d->buf[p + 1] & 0x7F) & check_mask);
}

/** Appends bytes to the replacement buffer, growing it. */
static bool wt_append(uint8_t **out, size_t *n, size_t *cap, const void *bytes, size_t count)
{
    if(*n + count > *cap)
    {
        size_t  ncap = *cap * 2;
        uint8_t *nb;

        while(ncap < *n + count) ncap *= 2;

        nb = realloc(*out, ncap);
        if(!nb) return false;

        *out = nb;
        *cap = ncap;
    }

    memcpy(*out + *n, bytes, count);
    *n += count;
    return true;
}

static bool wt_append_marker(uint8_t **out, size_t *n, size_t *cap, unsigned bit, bool on)
{
    uint8_t m[2] = {WT_MARK_ATTR, (uint8_t)(wt_attr_num(bit) | (on ? 0x80 : 0))};

    return wt_append(out, n, cap, m, 2);
}

/** Rewrites the selection [s, e) so every character in it carries the wanted state of the checked
 *  bits, restoring the state governing the first character after it. The checked bits' interior
 *  markers are dropped (redundant under a uniform wanted state) and only the transitions emit new
 *  ones, so applying and removing an attribute round-trips instead of accumulating marker pairs.
 *  Checked markers sitting at e are absorbed into the replaced region; a run needed for restoration
 *  goes back unchanged and only fields it does not cover get new markers. The selection is left
 *  fixed over the formatted text, the cursor at its end. */
static void wt_attr_rewrite(wt_doc *d, size_t s, size_t e, unsigned check_mask, unsigned want_inside)
{
    size_t   cap = (e - s) + 16, n = 0, restore = 0;
    uint8_t *out = malloc(cap);
    unsigned emitted, target, present = 0;
    size_t   p, q, marker_start;
    bool     changed, needed;

    if(!out) return;

    /* Absorb the checked markers sitting at e into the replaced region. */
    marker_start = e;
    while(is_checked_marker(d, e, d->len, check_mask))
    {
        unsigned bit = wt_attr_bit(d->buf[e + 1] & 0x7F);
        if(bit & check_mask) present |= bit;
        e += 2;
    }

    emitted = wt_attr_state_at(d, s) & check_mask;
    p       = s;

    while(p < e)
    {
        uint8_t b = d->buf[p];

        if(b == 0)
        {
            /* The paragraph separator: copied, and the state starts at zero past it. */
            if(!wt_append(&out, &n, &cap, &b, 1)) { free(out); return; }
            emitted = 0;
            p++;
            continue;
        }

        if(b == WT_MARK_ATTR && p + 1 < e)
        {
            unsigned bit = wt_attr_bit(d->buf[p + 1] & 0x7F);

            if(bit & check_mask)
            {
                p += 2; /* dropped: redundant under the uniform wanted state */
                continue;
            }

            /* Another attribute's marker: copied verbatim. */
            if(!wt_append(&out, &n, &cap, d->buf + p, 2)) { free(out); return; }
            p += 2;
            continue;
        }

        if(b < 0x20)
        {
            size_t ml = wt_marker_len(d->buf + p, e - p);

            if(!wt_append(&out, &n, &cap, d->buf + p, ml)) { free(out); return; }
            p += ml;
            continue;
        }

        /* The character: emit the markers that bring its state to the wanted one, then copy it. */
        {
            uint32_t cp;
            size_t   clen = wt_utf8_decode(d->buf + p, e - p, &cp);

            for(unsigned bit = WT_ATTR_BOLD; bit <= WT_ATTR_UNDERLINE; bit <<= 1)
            {
                if(!(check_mask & bit)) continue;
                if((emitted & bit) == (want_inside & bit)) continue;

                if(!wt_append_marker(&out, &n, &cap, bit, (want_inside & bit) != 0)) { free(out); return; }

                emitted = (emitted & ~bit) | (want_inside & bit);
            }

            if(!wt_append(&out, &n, &cap, d->buf + p, clen)) { free(out); return; }
            p += clen;
        }
    }

    /* Restore the state governing the first character after the region, unless it runs to the
     *  end: the leak at e, then the markers up to that character, with the state starting at zero
     *  at each paragraph crossed. */
    if(e < d->len)
    {
        target = wt_attr_state_at(d, e) & check_mask;
        q      = e;

        while(q < d->len)
        {
            uint8_t b = d->buf[q];

            if(b == 0)
            {
                target = 0;
                q++;
                continue;
            }

            if(b == WT_MARK_ATTR && q + 1 < d->len)
            {
                unsigned m   = d->buf[q + 1];
                unsigned bit = wt_attr_bit(m & 0x7F);

                if(bit & check_mask)
                {
                    present |= bit;
                    if(m & 0x80) target |= bit & check_mask;
                    else         target &= ~(bit & check_mask);
                }

                q += 2;
                continue;
            }

            if(b < 0x20)
            {
                q += wt_marker_len(d->buf + q, d->len - q);
                continue;
            }

            break; /* the first character after the region */
        }

        needed = (emitted & check_mask) != (target & check_mask);
        for(unsigned bit = WT_ATTR_BOLD; bit <= WT_ATTR_UNDERLINE; bit <<= 1)
        {
            if(!(check_mask & bit) || (present & bit)) continue;
            if((emitted & bit) == (target & bit)) continue;

            if(!wt_append_marker(&out, &n, &cap, bit, (target & bit) != 0)) { free(out); return; }

            emitted = (emitted & ~bit) | (target & bit);
            restore += 2; /* the marker's bytes, kept out of the selection */
        }

        if(needed && e > marker_start)
        {
            if(!wt_append(&out, &n, &cap, d->buf + marker_start, e - marker_start))
            {
                free(out);
                return;
            }
            restore += e - marker_start;
        }
    }

    /* Splice: replace [s, e) with the replacement. */
    changed = n != e - s || (n && memcmp(d->buf + s, out, n) != 0);
    if(!wt_doc_reserve(d, d->len - (e - s) + n)) { free(out); return; }

    memmove(d->buf + s + n, d->buf + e, d->len - e);
    memcpy(d->buf + s, out, n);
    d->len = d->len - (e - s) + n;
    free(out);

    if(changed) d->edit_gen++;
    d->layout_dirty = true;

    /* The selection stays over the formatted text, fixed; the cursor at its end. */
    d->sel_start  = s;
    d->sel_end    = s + n - restore;
    d->sel_fixed  = true;
    d->sel_anchor = s;
    d->cursor     = d->sel_end;
    wt_normalize(d);
}

void wt_doc_attr_toggle(wt_doc *d, unsigned bit)
{
    size_t   s, e, p;
    unsigned cur;
    bool     all_on = true;

    if(!wt_doc_selection(d, &s, &e)) return;
    if(!(bit & WT_ATTR_ALL)) return;

    /* Uniform? Walk the characters, tracking the bit through the markers and the paragraph
     *  resets. */
    cur = wt_attr_state_at(d, s);
    p   = s;

    while(p < e)
    {
        uint8_t b = d->buf[p];

        if(b == 0)
        {
            cur = 0;
            p++;
            continue;
        }

        if(b == WT_MARK_ATTR && p + 1 < e)
        {
            unsigned m   = d->buf[p + 1];
            unsigned bbit = wt_attr_bit(m & 0x7F);

            if(bbit)
            {
                if(m & 0x80) cur |= bbit;
                else         cur &= ~bbit;
            }

            p += 2;
            continue;
        }

        if(b < 0x20)
        {
            p += wt_marker_len(d->buf + p, e - p);
            continue;
        }

        if(!(cur & bit)) all_on = false;

        {
            uint32_t cp;
            p += wt_utf8_decode(d->buf + p, e - p, &cp);
        }
    }

    /* Choosing an active attribute removes it, as the original's tutorial has it. */
    wt_attr_rewrite(d, s, e, bit, all_on ? 0 : bit);
}

void wt_doc_attr_normal(wt_doc *d)
{
    size_t s, e;

    if(!wt_doc_selection(d, &s, &e)) return;

    wt_attr_rewrite(d, s, e, WT_ATTR_ALL, 0);
}

/** True when the marker at p is a size marker. */
static bool is_size_marker(const wt_doc *d, size_t p, size_t end)
{
    return p + 1 < end && d->buf[p] == WT_MARK_SIZE;
}

/** Appends a size marker: the em size itself, or WT_SIZE_DEFAULT for the document's default, so
 *  the pair never contains the zero byte that separates paragraphs. */
static bool wt_append_size(uint8_t **out, size_t *n, size_t *cap, unsigned size)
{
    uint8_t m[2] = {WT_MARK_SIZE, (uint8_t)(size == 0 ? WT_SIZE_DEFAULT : size)};

    return wt_append(out, n, cap, m, 2);
}

/** Rewrites [start, end) so every character carries the em size @p size in pixels (0: the
 *  document's default), restoring the size governing the first character after it. Interior size
 *  markers are dropped (redundant under the uniform wanted size) and only the transitions emit
 *  new ones, so setting and clearing a size round-trips instead of accumulating markers; size
 *  markers sitting at end are absorbed, with a needed run preserved and only an uncovered size
 *  restore emitted. The selection is left fixed over the formatted text, the cursor at its end,
 *  as the attribute rewrite leaves them. */
void wt_doc_size_set(wt_doc *d, size_t start, size_t end, unsigned size)
{
    size_t   s = start, e = end;
    size_t   cap = (e - s) + 16, n = 0, restore = 0;
    uint8_t *out = malloc(cap);
    unsigned emitted, target;
    size_t   p, q, marker_start;
    bool     changed, needed, present = false;

    if(!out) return;

    if(size > 254) size = 254; /* 255 is the default's sentinel, not an em size */

    /* Absorb the size markers sitting at e into the replaced region. */
    marker_start = e;
    while(is_size_marker(d, e, d->len))
    {
        present = true;
        e += 2;
    }

    emitted = wt_size_at(d, s);
    p       = s;

    while(p < e)
    {
        uint8_t b = d->buf[p];

        if(b == 0)
        {
            /* The paragraph separator: copied, and the size starts at the default past it. */
            if(!wt_append(&out, &n, &cap, &b, 1)) { free(out); return; }
            emitted = 0;
            p++;
            continue;
        }

        if(b == WT_MARK_SIZE && p + 1 < e)
        {
            p += 2; /* dropped: redundant under the uniform wanted size */
            continue;
        }

        if(b < 0x20)
        {
            size_t ml = wt_marker_len(d->buf + p, e - p);

            if(!wt_append(&out, &n, &cap, d->buf + p, ml)) { free(out); return; }
            p += ml;
            continue;
        }

        /* The character: emit the marker that brings its size to the wanted one, then copy it. */
        {
            uint32_t cp;
            size_t   clen = wt_utf8_decode(d->buf + p, e - p, &cp);

            if(emitted != size)
            {
                if(!wt_append_size(&out, &n, &cap, size)) { free(out); return; }
                emitted = size;
            }

            if(!wt_append(&out, &n, &cap, d->buf + p, clen)) { free(out); return; }
            p += clen;
        }
    }

    /* Restore the size governing the first character after the region, unless it runs to the
     *  end: the size at e, then the markers up to that character, the default at each paragraph
     *  crossed. */
    if(e < d->len)
    {
        target = wt_size_at(d, e);
        q      = e;

        while(q < d->len)
        {
            uint8_t b = d->buf[q];

            if(b == 0)
            {
                target = 0;
                q++;
                continue;
            }

            if(b == WT_MARK_SIZE && q + 1 < d->len)
            {
                target = wt_size_decode(d->buf[q + 1]);
                present = true;
                q += 2;
                continue;
            }

            if(b < 0x20)
            {
                q += wt_marker_len(d->buf + q, d->len - q);
                continue;
            }

            break; /* the first character after the region */
        }

        needed = emitted != target;
        if(!present && emitted != target)
        {
            if(!wt_append_size(&out, &n, &cap, target)) { free(out); return; }
            emitted = target;
            restore += 2; /* the marker's bytes, kept out of the selection */
        }

        if(needed && e > marker_start)
        {
            if(!wt_append(&out, &n, &cap, d->buf + marker_start, e - marker_start))
            {
                free(out);
                return;
            }
            restore += e - marker_start;
        }
    }

    /* Splice: replace [s, e) with the replacement. */
    changed = n != e - s || (n && memcmp(d->buf + s, out, n) != 0);
    if(!wt_doc_reserve(d, d->len - (e - s) + n)) { free(out); return; }

    memmove(d->buf + s + n, d->buf + e, d->len - e);
    memcpy(d->buf + s, out, n);
    d->len = d->len - (e - s) + n;
    free(out);

    if(changed) d->edit_gen++;
    d->layout_dirty = true;

    /* The selection stays over the formatted text, fixed; the cursor at its end. */
    d->sel_start  = s;
    d->sel_end    = s + n - restore;
    d->sel_fixed  = true;
    d->sel_anchor = s;
    d->cursor     = d->sel_end;
    wt_normalize(d);
}

/* ----- The complete character style: attributes, size and typeface. ----- */

#define WT_STYLE_ATTR 0x01u
#define WT_STYLE_SIZE 0x02u
#define WT_STYLE_FONT 0x04u
#define WT_STYLE_ALL  (WT_STYLE_ATTR | WT_STYLE_SIZE | WT_STYLE_FONT)

typedef struct
{
    unsigned    attr, size;
    const char *font;
    size_t      font_len;
} wt_style_state;

/** Applies one marker to a style state and returns its byte length. */
static size_t style_marker_apply(const wt_doc *d, size_t p, size_t end, wt_style_state *st)
{
    uint8_t b    = d->buf[p];
    size_t  ml   = wt_marker_len(d->buf + p, end - p);
    uint8_t param = p + 1 < end ? d->buf[p + 1] : 0;

    if(b == WT_MARK_ATTR && p + 1 < end)
    {
        unsigned bit = wt_attr_bit(param & 0x7F);

        if(bit)
        {
            if(param & 0x80) st->attr |= bit;
            else             st->attr &= ~bit;
        }
    }
    else if(b == WT_MARK_SIZE && p + 1 < end)
        st->size = wt_size_decode(param);
    else if(b == WT_MARK_FONT && p + 1 < end)
        st->font_len = wt_font_marker(d->buf + p, end - p, &st->font);

    return ml;
}

/** The complete style governing off, scanned once from its paragraph's start. */
static wt_style_state style_at(const wt_doc *d, size_t off)
{
    wt_style_state st = {0, 0, NULL, 0};
    size_t         p  = para_start(d, off);

    if(off > d->len) off = d->len;

    while(p < off)
    {
        uint8_t b = d->buf[p];

        if(b == 0)
        {
            st = (wt_style_state){0, 0, NULL, 0};
            p++;
            continue;
        }

        if(b < 0x20)
        {
            p += style_marker_apply(d, p, off, &st);
            continue;
        }

        p += wt_utf8_decode(d->buf + p, off - p, &(uint32_t){0});
    }

    return st;
}

size_t wt_font_at(const wt_doc *d, size_t off, const char **name)
{
    wt_style_state st = style_at(d, off);

    *name = st.font;
    return st.font_len;
}

static bool font_equal(const char *a, size_t alen, const char *b, size_t blen)
{
    return alen == blen && (!alen || memcmp(a, b, alen) == 0);
}

static unsigned style_marker_field(uint8_t b)
{
    if(b == WT_MARK_ATTR) return WT_STYLE_ATTR;
    if(b == WT_MARK_SIZE) return WT_STYLE_SIZE;
    if(b == WT_MARK_FONT) return WT_STYLE_FONT;
    return 0;
}

/** Records the style fields an existing marker restores, so a rewrite does not emit a duplicate. */
static void style_coverage(const wt_doc *d, size_t p, size_t end, unsigned *present,
                           unsigned *attr_present)
{
    uint8_t b = d->buf[p];

    if(b == WT_MARK_ATTR && p + 1 < end)
    {
        unsigned bit = wt_attr_bit(d->buf[p + 1] & 0x7F);
        if(bit) *attr_present |= bit;
    }
    else if(b == WT_MARK_SIZE && p + 1 < end) *present |= WT_STYLE_SIZE;
    else if(b == WT_MARK_FONT && p + 1 < end) *present |= WT_STYLE_FONT;
}

/** A marker's file name is printable ASCII, never a control byte or the paragraph's NUL. */
static bool font_name_valid(const char *name, size_t name_len)
{
    if(!name || !name_len || name_len > WT_FONT_NAME_MAX) return false;

    for(size_t i = 0; i < name_len; i++)
        if((uint8_t)name[i] < 0x20 || (uint8_t)name[i] > 0x7E) return false;

    return true;
}

/** Appends a font marker: 05 FF for the default, or 05 <length> <bytes> for a named face. */
static bool wt_append_font(uint8_t **out, size_t *n, size_t *cap, const char *name, size_t name_len)
{
    uint8_t m[2] = {WT_MARK_FONT, WT_FONT_DEFAULT};

    if(name_len && !font_name_valid(name, name_len)) return false;

    if(name && name_len)
    {
        m[1] = (uint8_t)name_len;
        return wt_append(out, n, cap, m, 2) && wt_append(out, n, cap, name, name_len);
    }

    return wt_append(out, n, cap, m, 2);
}

/** Emits the checked transitions from one style to another, updating @p from. */
static bool style_transition(uint8_t **out, size_t *n, size_t *cap, unsigned fields,
                             wt_style_state *from, const wt_style_state *to)
{
    if(fields & WT_STYLE_ATTR)
        for(unsigned bit = WT_ATTR_BOLD; bit <= WT_ATTR_UNDERLINE; bit <<= 1)
        {
            if((from->attr & bit) == (to->attr & bit)) continue;
            if(!wt_append_marker(out, n, cap, bit, (to->attr & bit) != 0)) return false;
            from->attr = (from->attr & ~bit) | (to->attr & bit);
        }

    if((fields & WT_STYLE_SIZE) && from->size != to->size)
    {
        if(!wt_append_size(out, n, cap, to->size)) return false;
        from->size = to->size;
    }

    if((fields & WT_STYLE_FONT) && !font_equal(from->font, from->font_len, to->font, to->font_len))
    {
        if(!wt_append_font(out, n, cap, to->font, to->font_len)) return false;
        from->font     = to->font;
        from->font_len = to->font_len;
    }

    return true;
}

/** Removes [from, to), whose clusters take their style markers with them, and puts back before the text that
 *  follows in the paragraph the style it had: a removed marker may have set or restored it. The cursor stays at
 *  @p from, before the markers put back, so what is typed there continues the text before it. */
static void wt_doc_remove_styled(wt_doc *d, size_t from, size_t to)
{
    if(to <= from || from >= d->len) return;
    if(to > d->len) to = d->len;

    /* The style the following text has, its typeface copied: the buffer moves under the removal. */
    wt_style_state after = style_at(d, to);
    char           font[WT_FONT_NAME_MAX];
    bool           follows = to < d->len && d->buf[to] != 0;

    if(after.font_len > sizeof(font)) after.font_len = sizeof(font);
    if(after.font) memcpy(font, after.font, after.font_len);
    after.font = after.font ? font : NULL;

    wt_doc_remove(d, from, to);

    if(!follows) return;

    wt_style_state now = style_at(d, from);
    size_t         cap = 2 * (WT_FONT_NAME_MAX + 16), n = 0;
    uint8_t       *out = malloc(cap);

    if(!out) return;

    if(style_transition(&out, &n, &cap, WT_STYLE_ALL, &now, &after) && n)
    {
        d->cursor = from;
        wt_doc_insert(d, out, n);
    }

    d->cursor = from;

    free(out);
}

/** Rewrites [s, e) with the checked style fields set to @p want, restoring every field governing
 *  the first following character in the same paragraph. Interior markers of checked fields are
 *  dropped; all other bytes and markers survive. Existing following markers cover the fields they
 *  carry, and a needed absorbed run goes back unchanged, so a semantic no-op stays byte-identical.
 *  One pass handles Normal without chaining offset-changing rewrites. */
static void style_rewrite(wt_doc *d, size_t s, size_t e, unsigned fields, const wt_style_state *want)
{
    size_t         cap, n = 0, restore = 0;
    uint8_t       *out;
    wt_style_state emitted, target;
    size_t         p, q, marker_start;
    unsigned       present = 0, attr_present = 0;
    bool           changed;

    s = normalize_offset(d, s);
    e = normalize_offset(d, e);
    if(e < s) e = s;

    cap = (e - s) + 32;
    out = malloc(cap);

    if(!out) return;

    marker_start = e;
    while(style_marker_field(e < d->len ? d->buf[e] : 0) & fields)
    {
        style_coverage(d, e, d->len, &present, &attr_present);
        e += wt_marker_len(d->buf + e, d->len - e);
    }

    emitted = style_at(d, s);
    p       = s;

    while(p < e)
    {
        uint8_t b = d->buf[p];

        if(b == 0)
        {
            if(!wt_append(&out, &n, &cap, &b, 1)) { free(out); return; }
            emitted = (wt_style_state){0, 0, NULL, 0};
            p++;
            continue;
        }

        if(b < 0x20)
        {
            size_t  ml    = wt_marker_len(d->buf + p, e - p);
            unsigned field = style_marker_field(b);

            if(field & fields)
            {
                p += ml; /* dropped: the wanted uniform state replaces it */
                continue;
            }

            if(!wt_append(&out, &n, &cap, d->buf + p, ml)) { free(out); return; }
            style_marker_apply(d, p, e, &emitted);
            p += ml;
            continue;
        }

        {
            uint32_t cp;
            size_t   clen = wt_utf8_decode(d->buf + p, e - p, &cp);

            if(!style_transition(&out, &n, &cap, fields, &emitted, want)) { free(out); return; }
            if(!wt_append(&out, &n, &cap, d->buf + p, clen)) { free(out); return; }
            p += clen;
        }
    }

    if(e < d->len)
    {
        wt_style_state restore_emitted;
        size_t         before;
        bool           follows = false, needed;

        target = style_at(d, e);
        q      = e;

        /* Restore only for a following character in the same paragraph. At a paragraph end the
         * separator and the following paragraph's own markers already preserve its style. */
        while(q < d->len)
        {
            uint8_t b = d->buf[q];

            if(b == 0) break;

            if(b < 0x20)
            {
                style_coverage(d, q, d->len, &present, &attr_present);
                q += style_marker_apply(d, q, d->len, &target);
                continue;
            }

            follows = true;
            break;
        }

        if(follows)
        {
            needed = ((fields & WT_STYLE_ATTR) && emitted.attr != target.attr) ||
                     ((fields & WT_STYLE_SIZE) && emitted.size != target.size) ||
                     ((fields & WT_STYLE_FONT) &&
                      !font_equal(emitted.font, emitted.font_len, target.font, target.font_len));

            /* Existing markers already restore the fields they carry. Emit only the other fields,
             * then put back an absorbed run that is needed instead of reordering it needlessly. */
            restore_emitted = emitted;
            for(unsigned bit = WT_ATTR_BOLD; bit <= WT_ATTR_UNDERLINE; bit <<= 1)
                if(attr_present & bit)
                    restore_emitted.attr = (restore_emitted.attr & ~bit) | (target.attr & bit);
            if(present & WT_STYLE_SIZE) restore_emitted.size = target.size;
            if(present & WT_STYLE_FONT)
            {
                restore_emitted.font     = target.font;
                restore_emitted.font_len = target.font_len;
            }

            before = n;
            if(!style_transition(&out, &n, &cap, fields, &restore_emitted, &target))
            {
                free(out);
                return;
            }
            restore = n - before;

            if(needed && e > marker_start)
            {
                if(!wt_append(&out, &n, &cap, d->buf + marker_start, e - marker_start))
                {
                    free(out);
                    return;
                }
                restore += e - marker_start;
            }
        }
    }

    changed = n != e - s || (n && memcmp(d->buf + s, out, n) != 0);
    if(!wt_doc_reserve(d, d->len - (e - s) + n)) { free(out); return; }

    memmove(d->buf + s + n, d->buf + e, d->len - e);
    memcpy(d->buf + s, out, n);
    d->len = d->len - (e - s) + n;
    free(out);

    if(changed) d->edit_gen++;
    d->layout_dirty = true;
    d->sel_start    = s;
    d->sel_end      = s + n - restore;
    d->sel_fixed    = true;
    d->sel_anchor   = s;
    d->cursor       = d->sel_end;
    wt_normalize(d);
}

void wt_doc_font_set(wt_doc *d, size_t start, size_t end, const char *name, size_t name_len)
{
    wt_style_state want = {0, 0, NULL, 0};

    if(name_len && !font_name_valid(name, name_len)) return;

    if(name && name_len)
    {
        want.font     = name;
        want.font_len = name_len;
    }

    style_rewrite(d, start, end, WT_STYLE_FONT, &want);
}

void wt_doc_style_normal(wt_doc *d)
{
    size_t         s, e;
    wt_style_state want = {0, 0, NULL, 0};

    if(!wt_doc_selection(d, &s, &e)) return;
    style_rewrite(d, s, e, WT_STYLE_ALL, &want);
}

bool wt_doc_insert_styled(wt_doc *d, const uint8_t *bytes, size_t n, unsigned attr, unsigned size,
                          const char *font, size_t font_len)
{
    size_t         cap, used = 0, prefix, start = d->cursor;
    uint8_t       *out;
    wt_style_state original, want, from;
    bool           ok, mid;

    if(!n) return true;

    start     = normalize_offset(d, start);
    d->cursor = start;

    if(size > 254) size = 254;
    if(font_len && !font_name_valid(font, font_len)) return false;
    if(!font) font_len = 0;

    original = style_at(d, start);
    want     = (wt_style_state){attr & WT_ATTR_ALL, size, font, font_len};
    from     = original;
    mid      = start < d->len && d->buf[start] != 0;
    cap      = n + 2 * (WT_FONT_NAME_MAX + 16);
    out      = malloc(cap);

    if(!out) return false;

    if(!style_transition(&out, &used, &cap, WT_STYLE_ALL, &from, &want)) { free(out); return false; }
    prefix = used;

    if(!wt_append(&out, &used, &cap, bytes, n)) { free(out); return false; }

    /* At mid-paragraph, restore the following text's style after the inserted bytes. At a
     * paragraph end the next paragraph already starts at the defaults, so no restore is needed. */
    if(mid && !style_transition(&out, &used, &cap, WT_STYLE_ALL, &want, &original))
    {
        free(out);
        return false;
    }

    ok = wt_doc_insert(d, out, used);

    if(ok)
    {
        d->cursor = start + prefix + n; /* before the restore markers, with the wanted style active */
        wt_normalize(d);
    }

    free(out);
    return ok;
}

/* ----- The selection. ----- */

bool wt_doc_selection(const wt_doc *d, size_t *start, size_t *end)
{
    size_t s, e;

    if(d->sel_fixed)
    {
        s = d->sel_start;
        e = d->sel_end;
    }
    else if(d->sel_anchor == WT_SEL_NONE) return false;
    else if(d->sel_anchor < d->cursor)
    {
        s = d->sel_anchor;
        e = d->cursor;
    }
    else
    {
        s = d->cursor;
        e = d->sel_anchor;
    }

    if(s > d->len) s = d->len;
    if(e > d->len) e = d->len;
    if(s >= e) return false;

    *start = s;
    *end   = e;
    return true;
}

void wt_doc_sel_begin(wt_doc *d)
{
    d->sel_anchor = d->cursor;
    d->sel_fixed  = false;
}

void wt_doc_sel_begin_at(wt_doc *d, size_t off)
{
    d->sel_anchor = off > d->len ? d->len : off;
    d->sel_fixed  = false;
}

void wt_doc_sel_end(wt_doc *d)
{
    size_t s, e;

    if(d->sel_anchor == WT_SEL_NONE || d->sel_fixed) return;

    /* The live range, then — when the cursor is its far end — the character at the cursor, which
     * the original's F6 includes. */
    if(!wt_doc_selection(d, &s, &e))
    {
        s = d->sel_anchor < d->cursor ? d->sel_anchor : d->cursor;
        e = d->sel_anchor < d->cursor ? d->cursor : d->sel_anchor;
    }

    if(d->cursor > d->sel_anchor)
    {
        size_t after = next_boundary(d, d->cursor);

        if(after > e) e = after;
    }

    d->sel_start = s;
    d->sel_end   = e;
    d->sel_fixed = true;
}

void wt_doc_sel_fix(wt_doc *d)
{
    size_t s, e;

    if(d->sel_anchor == WT_SEL_NONE || d->sel_fixed) return;

    if(!wt_doc_selection(d, &s, &e))
    {
        wt_doc_sel_clear(d); /* an empty range is a click, not a selection */
        return;
    }

    d->sel_start = s;
    d->sel_end   = e;
    d->sel_fixed = true;
}

void wt_doc_sel_set(wt_doc *d, size_t start, size_t end)
{
    if(start > d->len) start = d->len;
    if(end > d->len) end = d->len;

    d->cursor     = start;
    d->sel_start  = start;
    d->sel_end    = end;
    d->sel_fixed  = true;
    d->sel_anchor = start;

    wt_normalize(d); /* the match can begin inside a marker's parameter bytes */
}

void wt_doc_sel_lines(wt_doc *d, int first_line, int last_line)
{
    wt_line a, b;

    if(first_line > last_line)
    {
        int t = first_line;
        first_line = last_line;
        last_line  = t;
    }

    if(!wt_doc_line_at(d, first_line, &a) || !wt_doc_line_at(d, last_line, &b)) return;

    d->sel_start  = a.start;
    d->sel_end    = b.end;
    d->sel_fixed  = true;
    d->sel_anchor = d->sel_start;
}

void wt_doc_sel_clear(wt_doc *d)
{
    d->sel_anchor = WT_SEL_NONE;
    d->sel_fixed  = false;
}