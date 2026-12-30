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
 * @brief WRITE.APP's document model; see doc.h.
 */

#include "doc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WT_DOC_GROW 4096

void wt_doc_init(wt_doc *d)
{
    memset(d, 0, sizeof(*d));
    d->sel_anchor = WT_SEL_NONE;
}

void wt_doc_free(wt_doc *d)
{
    free(d->buf);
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

bool wt_doc_load(wt_doc *d, const char *path)
{
    FILE  *f = fopen(path, "rb");
    long   size;
    uint8_t *data;

    if(!f) return false;

    if(fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0)
    {
        fclose(f);
        return false;
    }

    data = malloc(size ? (size_t)size : 1);

    if(!data)
    {
        fclose(f);
        return false;
    }

    if(size && fread(data, 1, (size_t)size, f) != (size_t)size)
    {
        free(data);
        fclose(f);
        return false;
    }

    fclose(f);

    /* The .DOC padding: 0x1A to a multiple of 128 bytes. The first 0x1A ends the document, as the
     * original's CP/M heritage has it. */
    size_t len = 0;

    while(len < (size_t)size && data[len] != 0x1A) len++;

    free(d->buf);
    d->buf = data;
    d->len = len;
    d->cap = (size_t)size ? (size_t)size : 1;

    snprintf(d->path, sizeof(d->path), "%s", path);

    d->cursor = 0;
    d->top    = 0;
    wt_doc_sel_clear(d);
    return true;
}

void wt_doc_clear(wt_doc *d)
{
    d->len    = 0;
    d->cursor = 0;
    d->top    = 0;
    d->path[0] = '\0';
    wt_doc_sel_clear(d);
}

/* ----- Display lines. A break is CR-LF, or a lone CR or LF. */

static bool wt_is_break(const wt_doc *d, size_t p)
{
    return p < d->len && (d->buf[p] == '\r' || d->buf[p] == '\n');
}

/** The break at p: its length in bytes (2 for CR-LF, 1 otherwise), 0 when p is not a break. */
static size_t wt_break_len(const wt_doc *d, size_t p)
{
    if(!wt_is_break(d, p)) return 0;

    if(d->buf[p] == '\r' && p + 1 < d->len && d->buf[p + 1] == '\n') return 2;

    return 1;
}

int wt_doc_line_count(const wt_doc *d)
{
    int    n = 1;
    size_t p = 0;

    while(p < d->len)
    {
        size_t bl = wt_break_len(d, p);

        if(bl)
        {
            n++;
            p += bl;
        }
        else p++;
    }

    return n;
}

bool wt_doc_line_at(const wt_doc *d, int idx, wt_line *out)
{
    int    n = 0;
    size_t start = 0, p = 0;

    if(idx < 0) return false;

    while(p < d->len)
    {
        size_t bl = wt_break_len(d, p);

        if(bl)
        {
            if(n == idx)
            {
                *out = (wt_line){start, p};
                return true;
            }

            n++;
            p += bl;
            start = p;
        }
        else p++;
    }

    if(n == idx)
    {
        *out = (wt_line){start, d->len};
        return true;
    }

    return false;
}

int wt_doc_line_of(const wt_doc *d, size_t off, wt_line *out)
{
    int    n = 0;
    size_t start = 0, p = 0;

    if(off > d->len) off = d->len;

    while(p < d->len)
    {
        size_t bl = wt_break_len(d, p);

        if(bl)
        {
            if(off <= p)
            {
                *out = (wt_line){start, p};
                return n;
            }

            n++;
            p += bl;
            start = p;
        }
        else p++;
    }

    *out = (wt_line){start, d->len};
    return n;
}

bool wt_byte_is_cell(uint8_t b)
{
    return b == 0x00 || b >= 0x20;
}

/** One byte's display width: the app's per-character advance, or the cell count without one. */
static int wt_advance_of(const wt_doc *d, uint8_t b)
{
    if(d->advance) return d->advance(b, d->advance_ctx);

    return wt_byte_is_cell(b) ? 1 : 0;
}

int wt_doc_col_of(const wt_doc *d, const wt_line *ln, size_t off)
{
    int col = 0;

    if(off > ln->end) off = ln->end;

    for(size_t p = ln->start; p < off; p++) col += wt_advance_of(d, d->buf[p]);

    return col;
}

size_t wt_doc_offset_of(const wt_doc *d, const wt_line *ln, int col)
{
    int    c = 0;
    size_t p = ln->start;

    if(col < 0) col = 0;

    while(p < ln->end)
    {
        int w = wt_advance_of(d, d->buf[p]);

        if(w > 0 && c + w > col)
        {
            /* The cluster's start, before any zero-width run its cell carries, so the cursor
             * never lands on an attribute symbol (in symbols mode every byte is a slot). */
            size_t q = p;

            if(!d->symbols)
                while(q > ln->start && !wt_byte_is_cell(d->buf[q - 1])) q--;

            return q;
        }

        c += w;
        p++;
    }

    return ln->end;
}

/* ----- The cursor. A slot is a cluster boundary or a line end; a cluster is a zero-width run plus
 * its cell byte (a trailing zero-width run with no cell is a cluster of its own). */

/** The slot before p within the line, or ln->start when p is the line's start. */
static size_t wt_slot_before(const wt_doc *d, const wt_line *ln, size_t p)
{
    size_t q;

    if(p <= ln->start) return ln->start;

    if(d->symbols) return p - 1; /* symbols mode: every byte boundary is a slot */

    q = p - 1;

    /* Walk back over the zero-width run that precedes the cluster's cell byte (or that forms a
     * trailing bare run). */
    while(q > ln->start && !wt_byte_is_cell(d->buf[q - 1])) q--;

    return q;
}

/** The slot after p within the line, or ln->end when p is the line's end. */
static size_t wt_slot_after(const wt_doc *d, const wt_line *ln, size_t p)
{
    size_t q = p;

    if(p >= ln->end) return ln->end;

    if(d->symbols) return p + 1;

    while(q < ln->end && !wt_byte_is_cell(d->buf[q])) q++; /* the zero-width run */

    if(q < ln->end) q++;                                   /* the cell byte */

    return q;
}

/** The original's cursor never rests after a trailing zero-width run at a line's end — its
 *  backward scan steps back over attribute symbols and the paragraph-end marker. Normalizes the
 *  cursor back over such a run; in symbols mode every byte is a slot and nothing moves. */
static void wt_normalize(wt_doc *d)
{
    wt_line ln;

    if(d->symbols) return;

    wt_doc_line_of(d, d->cursor, &ln);

    if(d->cursor == ln.end)
        while(d->cursor > ln.start && !wt_byte_is_cell(d->buf[d->cursor - 1])) d->cursor--;
}

size_t wt_doc_left(wt_doc *d)
{
    wt_line ln;
    int     idx = wt_doc_line_of(d, d->cursor, &ln);

    if(d->cursor > ln.start)
        d->cursor = wt_slot_before(d, &ln, d->cursor);
    else if(idx > 0)
    {
        wt_doc_line_at(d, idx - 1, &ln);
        d->cursor = ln.end;
    }

    wt_normalize(d);
    return d->cursor;
}

size_t wt_doc_right(wt_doc *d)
{
    wt_line ln;
    int     idx = wt_doc_line_of(d, d->cursor, &ln);

    if(d->cursor < ln.end)
    {
        d->cursor = wt_slot_after(d, &ln, d->cursor);

        /* A bare trailing zero-width run leaves the cursor at the line's end, where it may not
         * rest: cross the break to the next line instead. */
        if(!d->symbols && d->cursor == ln.end && ln.end > ln.start &&
           !wt_byte_is_cell(d->buf[ln.end - 1]) && idx + 1 < wt_doc_line_count(d))
        {
            wt_doc_line_at(d, idx + 1, &ln);
            d->cursor = ln.start;
        }
    }
    else if(idx + 1 < wt_doc_line_count(d))
    {
        wt_doc_line_at(d, idx + 1, &ln);
        d->cursor = ln.start;
    }

    wt_normalize(d);
    return d->cursor;
}

/** Moves the cursor to the line idx keeping the display width position, clamped to that line's end. */
static void wt_doc_goto_line(wt_doc *d, int idx)
{
    wt_line cur, tgt;
    int     col;

    wt_doc_line_of(d, d->cursor, &cur);
    col = wt_doc_col_of(d, &cur, d->cursor);

    if(!wt_doc_line_at(d, idx, &tgt)) return;

    d->cursor = wt_doc_offset_of(d, &tgt, col);
}

size_t wt_doc_up(wt_doc *d)
{
    wt_line ln;
    int     idx = wt_doc_line_of(d, d->cursor, &ln);

    if(idx > 0) wt_doc_goto_line(d, idx - 1);

    wt_normalize(d);
    return d->cursor;
}

size_t wt_doc_down(wt_doc *d)
{
    wt_line ln;
    int     idx = wt_doc_line_of(d, d->cursor, &ln);

    if(idx + 1 < wt_doc_line_count(d)) wt_doc_goto_line(d, idx + 1);

    wt_normalize(d);
    return d->cursor;
}

size_t wt_doc_line_start(wt_doc *d)
{
    wt_line ln;

    wt_doc_line_of(d, d->cursor, &ln);
    d->cursor = ln.start;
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

    if(!wt_doc_line_at(d, line, &ln))
    {
        /* Below the last line: the document's end. */
        d->cursor = d->len;
        wt_normalize(d);
        return;
    }

    d->cursor = wt_doc_offset_of(d, &ln, col);
    wt_normalize(d);
}

/* ----- Editing. */

bool wt_doc_insert(wt_doc *d, const uint8_t *bytes, size_t n)
{
    if(!wt_doc_reserve(d, d->len + n)) return false;

    memmove(d->buf + d->cursor + n, d->buf + d->cursor, d->len - d->cursor);
    memcpy(d->buf + d->cursor, bytes, n);
    d->len += n;
    d->cursor += n;
    return true;
}

/** Deletes the bytes [from, to), moving the cursor to from when it was inside. */
static void wt_doc_remove(wt_doc *d, size_t from, size_t to)
{
    if(from >= to || to > d->len) return;

    memmove(d->buf + from, d->buf + to, d->len - to);
    d->len -= to - from;

    if(d->cursor >= to) d->cursor -= to - from;
    else if(d->cursor > from) d->cursor = from;
}

void wt_doc_backspace(wt_doc *d)
{
    wt_line ln;
    int     idx;

    if(d->cursor == 0) return;

    idx = wt_doc_line_of(d, d->cursor, &ln);

    if(d->cursor == ln.start && idx > 0)
    {
        /* At a line's start: drop the break before the line, and the previous line's 0x14
         * paragraph-end symbol with it, joining the lines as one paragraph. */
        wt_line prev;
        size_t  from;

        wt_doc_line_at(d, idx - 1, &prev);
        from = prev.end;

        if(prev.end > prev.start && d->buf[prev.end - 1] == 0x14) from = prev.end - 1;

        wt_doc_remove(d, from, ln.start);
        d->cursor = from;
        wt_normalize(d);
        return;
    }

    /* Elsewhere: delete the previous cluster, its zero-width run with its cell. */
    size_t q = wt_slot_before(d, &ln, d->cursor);

    wt_doc_remove(d, q, d->cursor);
    d->cursor = q;
    wt_normalize(d);
}

void wt_doc_delete(wt_doc *d)
{
    wt_line ln;

    if(d->cursor >= d->len) return;

    wt_doc_line_of(d, d->cursor, &ln);

    if(d->cursor == ln.end)
    {
        /* At a line's end: drop the break after the line, joining the next line up. */
        size_t bl = wt_break_len(d, ln.end);

        if(bl) wt_doc_remove(d, ln.end, ln.end + bl);
        wt_normalize(d);
        return;
    }

    /* Elsewhere: delete the cluster at the cursor. */
    size_t q = wt_slot_after(d, &ln, d->cursor);

    wt_doc_remove(d, d->cursor, q);
    wt_normalize(d);
}

/* ----- Reformat. */

/** The paragraph at the cursor: [start, end) holding its content bytes, end at the 0x14
 *  paragraph-end symbol (excluded) or the document's end. The cursor resting on a paragraph-end
 *  symbol belongs to the paragraph it ends. */
static void wt_paragraph_at(const wt_doc *d, size_t *start, size_t *end)
{
    size_t s = 0, e = d->len;

    for(size_t p = d->cursor; p > 0; p--)
    {
        if(d->buf[p - 1] == 0x14)
        {
            s = p + wt_break_len(d, p); /* past the 0x14 and its break */
            break;
        }
    }

    for(size_t p = d->cursor; p < d->len; p++)
        if(d->buf[p] == 0x14)
        {
            e = p;
            break;
        }

    *start = s;
    *end   = e;
}

size_t wt_doc_reformat(wt_doc *d, int wrap_width)
{
    size_t start, end;

    if(wrap_width <= 0) return d->cursor;

    wt_paragraph_at(d, &start, &end);

    if(end <= start) return d->cursor;

    /* A break ending the span — the doc-end paragraph's last line terminator — is kept as is. */
    size_t term_len = 0;

    if(d->buf[end - 1] == '\n')
        term_len = (end - start >= 2 && d->buf[end - 2] == '\r') ? 2 : 1;
    else if(d->buf[end - 1] == '\r')
        term_len = 1;

    size_t body_end = end - term_len;

    if(body_end <= start) return d->cursor;

    /* The joined paragraph: its bytes with each display-line break restored to the space the wrap
     * consumed, as the original's REFORM module does — reformatting is idempotent because of it. */
    uint8_t *joined = malloc(body_end - start);
    uint8_t *out    = malloc(3 * (body_end - start) + term_len + 16);

    if(!joined || !out)
    {
        free(joined);
        free(out);
        return d->cursor;
    }

    size_t jlen = 0, jcursor = SIZE_MAX;

    for(size_t p = start; p < body_end; )
    {
        if(p == d->cursor) jcursor = jlen;

        size_t bl = wt_break_len(d, p);

        if(bl)
        {
            joined[jlen++] = 0x20;
            p += bl;
            continue;
        }

        joined[jlen++] = d->buf[p];
        p++;
    }

    if(jcursor == SIZE_MAX) jcursor = jlen; /* the cursor at the body's end */

    /* Re-split greedily at the last space before the width, the wrap point's space consumed by the
     * break; a word longer than the width hard-breaks at the width. The cursor is mapped through
     * the rewrite. */
    size_t olen = 0, ocursor = SIZE_MAX, i = 0;

    while(i < jlen)
    {
        int    acc = 0;
        size_t sp = SIZE_MAX, k = i;

        while(k < jlen)
        {
            int w = wt_advance_of(d, joined[k]);

            if(joined[k] == 0x20) sp = k; /* a space at the margin still breaks there */

            if(k > i && acc + w > wrap_width) break;

            acc += w;
            k++;
        }

        bool   consumed = k < jlen && sp != SIZE_MAX;
        size_t brk      = consumed ? sp : k;

        if(jcursor >= i && jcursor < brk) ocursor = olen + (jcursor - i);

        memcpy(out + olen, joined + i, brk - i);
        olen += brk - i;

        if(k >= jlen) break; /* the last line takes no break */

        if(consumed && jcursor == brk) ocursor = olen + 2; /* the cursor on the consumed space */

        out[olen++] = '\r';
        out[olen++] = '\n';

        i = consumed ? brk + 1 : brk;
    }

    size_t body_olen = olen;

    if(term_len)
    {
        memcpy(out + olen, d->buf + body_end, term_len);
        olen += term_len;
    }

    if(jcursor == jlen) ocursor = body_olen;

    /* Replace the paragraph's bytes, keeping the cursor's logical position. */
    size_t old = end - start;

    if(!wt_doc_reserve(d, d->len - old + olen))
    {
        free(joined);
        free(out);
        return d->cursor;
    }

    memmove(d->buf + start + olen, d->buf + end, d->len - end);
    memcpy(d->buf + start, out, olen);
    d->len = d->len - old + olen;

    if(d->cursor >= end) d->cursor = start + olen; /* on the paragraph-end symbol or past the terminator */
    else                 d->cursor = start + (ocursor == SIZE_MAX ? body_olen : ocursor);

    wt_doc_sel_clear(d);
    wt_normalize(d);

    free(joined);
    free(out);
    return d->cursor;
}


/** Splits the cursor's display line when it overflows the wrap width, as typing at the margin does
 *  in the original: at the last space before the width, the space consumed by the break, or hard at
 *  the width when no space fits. Repeats while the cursor's line still overflows. Returns true when
 *  any split happened. */
bool wt_doc_wrap_line(wt_doc *d, int wrap_width)
{
    bool split = false;

    if(wrap_width <= 0) return false;

    for(int guard = 0; guard < 64; guard++)
    {
        wt_line ln;
        int    acc = 0;
        size_t sp = SIZE_MAX, k;

        wt_doc_line_of(d, d->cursor, &ln);

        for(k = ln.start; k < ln.end; k++)
        {
            int w = wt_advance_of(d, d->buf[k]);

            if(d->buf[k] == 0x20) sp = k;

            if(acc + w > wrap_width) break;

            acc += w;
        }

        if(k >= ln.end) break; /* the line fits */

        bool   consumed = sp != SIZE_MAX;
        size_t brk      = consumed ? sp : k;

        if(consumed)
        {
            /* The wrap point's space becomes the break. */
            if(!wt_doc_reserve(d, d->len + 1)) break;

            d->buf[brk] = '\r';
            memmove(d->buf + brk + 2, d->buf + brk + 1, d->len - brk - 1);
            d->buf[brk + 1] = '\n';
            d->len++;

            if(d->cursor > brk) d->cursor++;
            else if(d->cursor == brk) d->cursor = brk + 2;
        }
        else
        {
            /* Hard break at the width. */
            if(!wt_doc_reserve(d, d->len + 2)) break;

            memmove(d->buf + brk + 2, d->buf + brk, d->len - brk);
            d->buf[brk]     = '\r';
            d->buf[brk + 1] = '\n';
            d->len += 2;

            if(d->cursor > brk) d->cursor += 2;
        }

        wt_doc_sel_clear(d);
        split = true;
    }

    if(split) wt_normalize(d);

    return split;
}

/* ----- The text attributes. ----- */

unsigned wt_attr_state_at(const wt_doc *d, size_t off)
{
    unsigned state = 0;

    if(off > d->len) off = d->len;

    for(size_t p = 0; p < off; p++)
    {
        switch(d->buf[p])
        {
            case 0x12: state ^= WT_ATTR_BOLD; break;
            case 0x1D: state ^= WT_ATTR_ITALIC; break;
            case 0x1F: state ^= WT_ATTR_UNDERLINE; break;
            case 0x14: state = 0; break; /* the state resets at each paragraph end */
            default: break;
        }
    }

    return state;
}

/* ----- The selection. ----- */

bool wt_doc_selection(const wt_doc *d, size_t *start, size_t *end)
{
    size_t s, e;

    if(d->sel_anchor == WT_SEL_NONE) return false;

    if(d->sel_fixed)
    {
        s = d->sel_start;
        e = d->sel_end;
    }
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
        wt_line ln;
        size_t  after;

        wt_doc_line_of(d, d->cursor, &ln);
        after = wt_slot_after(d, &ln, d->cursor);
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

/* ----- Applying attributes to the selection. ----- */

/** The toggle byte of an attribute bit. */
static uint8_t wt_attr_byte(unsigned bit)
{
    switch(bit)
    {
        case WT_ATTR_BOLD:      return 0x12;
        case WT_ATTR_ITALIC:    return 0x1D;
        case WT_ATTR_UNDERLINE: return 0x1F;
        default:                return 0;
    }
}

/** Appends a byte to the replacement buffer, growing it. */
static bool wt_append(uint8_t **out, size_t *n, size_t *cap, uint8_t b)
{
    if(*n >= *cap)
    {
        uint8_t *nb = realloc(*out, *cap * 2);
        if(!nb) return false;
        *out = nb;
        *cap *= 2;
    }

    (*out)[(*n)++] = b;
    return true;
}

/** True when the byte is a toggle of a checked bit. */
static bool wt_is_checked_toggle(uint8_t b, unsigned check_mask)
{
    return (b == 0x12 && (check_mask & WT_ATTR_BOLD)) || (b == 0x1D && (check_mask & WT_ATTR_ITALIC)) ||
           (b == 0x1F && (check_mask & WT_ATTR_UNDERLINE));
}

/** Rewrites the selection [s, e) so every cell in it carries the wanted state of the checked bits,
 *  restoring the state governing the first cell after it. Interior toggles of the checked bits are
 *  dropped (redundant under a uniform wanted state) and only the transitions emit new ones, so
 *  applying and removing an attribute round-trips to the exact original bytes. Checked toggles
 *  sitting at e are absorbed into the replaced region, their effect reproduced by the emitted
 *  restores. The selection is left fixed over the formatted text, the cursor at its end. */
static void wt_attr_rewrite(wt_doc *d, size_t s, size_t e, unsigned check_mask, unsigned want_inside)
{
    size_t   cap = (e - s) + 16, n = 0, restore = 0;
    uint8_t *out = malloc(cap);
    unsigned emitted, target;
    size_t   p, q;

    if(!out) return;

    /* Absorb the checked toggles sitting at e into the replaced region. */
    while(e < d->len && wt_is_checked_toggle(d->buf[e], check_mask)) e++;

    emitted = wt_attr_state_at(d, s) & check_mask;
    p       = s;

    while(p < e)
    {
        uint8_t b = d->buf[p];

        if(wt_is_checked_toggle(b, check_mask))
        {
            p++; /* dropped: redundant under the uniform wanted state */
            continue;
        }

        if(!wt_byte_is_cell(b))
        {
            /* Copied zero-width byte: breaks and other controls; the paragraph end resets. */
            if(!wt_append(&out, &n, &cap, b)) { free(out); return; }
            if(b == 0x14) emitted = 0;
            p++;
            continue;
        }

        /* The cell: emit the toggles that bring its state to the wanted one, then copy it. */
        for(unsigned bit = WT_ATTR_BOLD; bit <= WT_ATTR_UNDERLINE; bit <<= 1)
        {
            if(!(check_mask & bit)) continue;
            if((emitted & bit) == (want_inside & bit)) continue;
            if(!wt_append(&out, &n, &cap, wt_attr_byte(bit))) { free(out); return; }
            emitted ^= bit;
        }

        if(!wt_append(&out, &n, &cap, b)) { free(out); return; }
        p++;
    }

    /* Restore the state governing the first cell after the region, unless it runs to the end. */
    if(e < d->len)
    {
        target = wt_attr_state_at(d, e) & check_mask;
        q      = e;

        while(q < d->len && !wt_byte_is_cell(d->buf[q]))
        {
            uint8_t b = d->buf[q];

            switch(b)
            {
                case 0x12: target ^= WT_ATTR_BOLD & check_mask; break;
                case 0x1D: target ^= WT_ATTR_ITALIC & check_mask; break;
                case 0x1F: target ^= WT_ATTR_UNDERLINE & check_mask; break;
                case 0x14: target = 0; break;
                default: break;
            }

            q++;
        }

        for(unsigned bit = WT_ATTR_BOLD; bit <= WT_ATTR_UNDERLINE; bit <<= 1)
        {
            if(!(check_mask & bit)) continue;
            if((emitted & bit) == (target & bit)) continue;
            if(!wt_append(&out, &n, &cap, wt_attr_byte(bit))) { free(out); return; }
            emitted ^= bit;
            restore++;
        }
    }

    /* Splice: replace [s, e) with the replacement. */
    if(!wt_doc_reserve(d, d->len - (e - s) + n)) { free(out); return; }

    memmove(d->buf + s + n, d->buf + e, d->len - e);
    memcpy(d->buf + s, out, n);
    d->len = d->len - (e - s) + n;
    free(out);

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

    /* Uniform? Walk the cells, tracking the bit through the toggles and the paragraph resets. */
    cur = wt_attr_state_at(d, s);
    p   = s;

    while(p < e)
    {
        while(p < e && !wt_byte_is_cell(d->buf[p]))
        {
            uint8_t b = d->buf[p++];

            switch(b)
            {
                case 0x12: cur ^= WT_ATTR_BOLD; break;
                case 0x1D: cur ^= WT_ATTR_ITALIC; break;
                case 0x1F: cur ^= WT_ATTR_UNDERLINE; break;
                case 0x14: cur = 0; break;
                default: break;
            }
        }

        if(p >= e) break;
        if(!(cur & bit)) all_on = false;
        p++; /* the cell */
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