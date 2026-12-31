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
 * @file fmt.c
 * @brief WRITE.APP's .FMT companion reader, the layout reverse-engineered in the MS-DOS VM (D501).
 *
 * The header's fields were mapped by saving the original's Page Format dialog with every field
 * changed and diffing the companion: 0x01 the page length, 0x03 the line spacing 0-based, 0x07 the
 * printing left margin, 0x0E pagination, 0x13 the first text line, 0x14 the last, 0x1B
 * justification and 0x1D document mode inverted. The ruler line was mapped by dragging the
 * original's margin marks and diffing: the marks are bytes in the line itself, so the screen
 * margins live nowhere else. The two bytes at 0x11C are a per-document id the original assigns at
 * creation; nothing in the format depends on them, and they are ignored.
 */

#include "fmt.h"

#include <stdio.h>
#include <string.h>

/* The .FMT layout (D501). */
#define WT_FMT_SIZE  384
#define WT_FMT_MARK  0x22 /* the header's 0xFA marker */
#define WT_FMT_RULER 0x23 /* the ruler line's first byte: column 1 */
#define WT_FMT_COLS  249  /* the ruler line's columns */

bool wt_fmt_path_for(const char *doc_path, char *out, size_t out_size)
{
    const char *dot  = strrchr(doc_path, '.');
    const char *bs   = strrchr(doc_path, '\\');
    size_t      stem;

    /* A dot before the last backslash belongs to a directory, not to the file's extension. */
    if(!dot || (bs && dot < bs)) dot = doc_path + strlen(doc_path);

    stem = (size_t)(dot - doc_path);

    if(stem + 5 > out_size) return false; /* ".FMT" and the NUL */

    memcpy(out, doc_path, stem);
    memcpy(out + stem, ".FMT", 5);

    return true;
}

bool wt_fmt_load(wt_fmt *fmt, const char *path)
{
    FILE   *f = fopen(path, "rb");
    uint8_t buf[WT_FMT_SIZE + 1];
    size_t  n;

    if(!f) return false;

    n = fread(buf, 1, sizeof(buf), f);

    fclose(f);

    if(n != WT_FMT_SIZE || buf[WT_FMT_MARK] != 0xFA) return false;

    fmt->page.page_length   = buf[0x01];
    fmt->page.line_spacing  = buf[0x03] + 1;
    fmt->page.print_margin  = buf[0x07];
    fmt->page.begins_on     = buf[0x13];
    fmt->page.ends_on       = buf[0x14];
    fmt->page.pagination    = buf[0x0E] != 0;
    fmt->page.justification = buf[0x1B] != 0;
    fmt->page.doc_mode      = buf[0x1D] == 0; /* stored inverted */

    fmt->left_col  = 0;
    fmt->right_col = 0;
    fmt->tab_count = 0;

    for(int off = WT_FMT_RULER; off < WT_FMT_RULER + WT_FMT_COLS; off++)
    {
        int col = off - WT_FMT_MARK; /* column c sits at offset 0x22 + c */

        switch(buf[off])
        {
            case '+':
                if(fmt->tab_count < WT_FMT_MAX_STOPS) fmt->tab_cols[fmt->tab_count++] = col;
                break;

            case '\\': fmt->left_col = col; break;

            case '/': /* the right margin; '*' while document mode is off */
            case '*': fmt->right_col = col; break;

            default: break;
        }
    }

    return true;
}

void wt_fmt_defaults(wt_fmt *fmt)
{
    /* WRITE.FMT's content, as the original's template carries it: the page format below, the left
     * margin at column 1, the right one at column 70, and the tab stops at columns 5, 15, ... 65
     * and 81, 91, ... 241 — the template's own pattern, with the stop at column 75 missing and
     * the ones past the right margin starting at 81, as the original's file has them (D501). */
    fmt->page.page_length   = 66;
    fmt->page.line_spacing  = 1;
    fmt->page.print_margin  = 1;
    fmt->page.begins_on     = 6;
    fmt->page.ends_on       = 60;
    fmt->page.doc_mode      = true;
    fmt->page.pagination    = true;
    fmt->page.justification = false;

    fmt->left_col  = 1;
    fmt->right_col = 70;
    fmt->tab_count = 0;

    for(int col = 5; col <= 65; col += 10) fmt->tab_cols[fmt->tab_count++] = col;

    for(int col = 81; col <= 241; col += 10) fmt->tab_cols[fmt->tab_count++] = col;
}