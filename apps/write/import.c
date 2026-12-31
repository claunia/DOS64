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
 * @file import.c
 * @brief WRITE.APP's importer: GEM Write's .DOC bytes converted into the native model; see
 *  import.h and D494.
 */

#include "import.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** The output buffer: the converted payloads, NUL-separated. The bound is generous — a byte
 *  becomes at most three UTF-8 bytes and a toggle at most a two-byte marker. */
typedef struct
{
    uint8_t *buf;
    size_t   len, cap;
    bool     failed;
} wt_out;

static void out_put(wt_out *o, const void *bytes, size_t n)
{
    if(o->failed) return;

    if(o->len + n > o->cap)
    {
        o->failed = true;
        return;
    }

    memcpy(o->buf + o->len, bytes, n);
    o->len += n;
}

static void out_u8(wt_out *o, unsigned v)
{
    uint8_t b = (uint8_t)v;
    out_put(o, &b, 1);
}

/** A display-line break in the .DOC bytes at p: its length (2 for CR-LF, 1 otherwise). */
static size_t doc_break_len(const uint8_t *buf, size_t len, size_t p)
{
    if(p >= len || (buf[p] != '\r' && buf[p] != '\n')) return 0;

    if(buf[p] == '\r' && p + 1 < len && buf[p + 1] == '\n') return 2;

    return 1;
}

bool wt_import_doc(wt_doc *d, const char *path)
{
    FILE    *f = NULL;
    long     size;
    uint8_t *data = NULL;
    wt_out   out = {0};
    size_t   len, p;
    bool     first = true;
    bool     ok = false;

    f = fopen(path, "rb");

    if(!f) return false;

    if(fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) goto done;

    data = malloc(size ? (size_t)size : 1);

    if(!data) goto done;

    if(size && fread(data, 1, (size_t)size, f) != (size_t)size) goto done;

    /* The .DOC padding: 0x1A to a multiple of 128 bytes; the first 0x1A ends the document. */
    len = 0;

    while(len < (size_t)size && data[len] != 0x1A) len++;

    out.cap = 3 * len + 64;
    out.buf = malloc(out.cap);

    if(!out.buf) goto done;

    /* Every paragraph span: the 0x14-delimited ones and the final doc-end span even when empty,
     * so the model's paragraph count survives the round trip through the format. */
    p = 0;

    for(;;)
    {
        size_t q = p, term = 0, body_end, i;
        unsigned state = 0;

        while(q < len && data[q] != 0x14) q++;

        /* A break ending the span — the doc-end paragraph's last line terminator, or a break
         *  before the paragraph-end symbol — is not text and is dropped, not joined. */
        if(q > p && data[q - 1] == '\n')
            term = (q - p >= 2 && data[q - 2] == '\r') ? 2 : 1;
        else if(q > p && data[q - 1] == '\r')
            term = 1;

        body_end = q - term;

        if(!first) out_u8(&out, 0); /* the payloads are NUL-separated in the model */
        first = false;

        for(i = p; i < body_end;)
        {
            uint8_t b = data[i];

            if(b == '\r' || b == '\n')
            {
                /* A display-line break inside the paragraph: the wrap point, restored to the
                 *  space the wrap consumed, as the original's REFORM module joins. */
                out_u8(&out, 0x20);
                i += doc_break_len(data, body_end, i);
                continue;
            }

            if(b == 0x12 || b == 0x1D || b == 0x1F)
            {
                unsigned bit  = b == 0x12 ? WT_ATTR_BOLD : b == 0x1D ? WT_ATTR_ITALIC : WT_ATTR_UNDERLINE;
                unsigned attr = b == 0x12 ? 1 : b == 0x1D ? 2 : 3;
                unsigned next = state ^ bit;

                /* The toggle tracked and emitted as an explicit marker: the attribute's new
                 *  state, not a toggle. The state starts at zero at each paragraph, as the
                 *  toggle semantics reset at the paragraph end. */
                out_u8(&out, WT_MARK_ATTR);
                out_u8(&out, attr | ((next & bit) ? 0x80 : 0));
                state = next;
                i++;
                continue;
            }

            if(b == 0x00)
            {
                /* The blank character as U+00A0 no-break space, so it never becomes a wrap
                 *  point. */
                out_u8(&out, 0xC2);
                out_u8(&out, 0xA0);
                i++;
                continue;
            }

            if(b < 0x20)
            {
                i++; /* another zero-width byte: none exists in the original's files; dropped */
                continue;
            }

            {
                char   utf8[4];
                size_t n = wt_cp437_to_utf8(b, utf8);
                out_put(&out, utf8, n);
            }
            i++;
        }

        if(q >= len) break;

        p = q + 1 + doc_break_len(data, len, q + 1);

        if(p > len) p = len;
    }

    if(out.failed) goto done;

    wt_doc_set_bytes(d, out.buf, out.len, path);
    out.buf = NULL; /* ownership moved to the document */
    ok = true;

done:
    if(f) fclose(f);

    free(data);
    free(out.buf);
    return ok;
}