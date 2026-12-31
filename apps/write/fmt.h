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
 * @file fmt.h
 * @brief WRITE.APP's .FMT companion: GEM Write's 384-byte format file, as the original stores it.
 *
 * A GEM Write document may have a .FMT companion of the same name holding its format — the ruler
 * (the margins and the tab stops) as an ASCII line, and the page format in a small header. The
 * layout is reverse-engineered from the original's own files and from controlled saves observed in
 * the MS-DOS VM (D501): the header at 0x00-0x22, the ruler line at 0x23-0x11B with one byte per
 * column — column c at offset 0x22 + c, ten columns to the inch — and 0x1A padding to 384 bytes.
 * The ruler line's bytes are '-' for an empty cell, '+' for a tab stop, '\\' for the left margin
 * and '/' for the right one ('*' instead while document mode is off). A document without a
 * companion falls back to the WRITE.FMT template's content, as the original does.
 */

#ifndef WRITE_FMT_H
#define WRITE_FMT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** The page format, the header's fields as the Page Format dialog shows them. */
    typedef struct
    {
        int  page_length;    /* the lines per page */
        int  line_spacing;   /* 1-based, as the dialog shows it; the file stores it 0-based */
        int  print_margin;   /* the printing left margin, in characters */
        int  begins_on;      /* the page's first text line */
        int  ends_on;        /* the page's last text line */
        bool doc_mode;       /* document mode; the file stores it inverted */
        bool pagination;
        bool justification;
    } wt_page_format;

    /** The .FMT file's content: the page format and the ruler, in the file's own units — the
     *  ruler's columns, 1-based, ten to the inch. */
    typedef struct
    {
        wt_page_format page;
        int left_col;  /* the left margin's column; 0 when the file has no mark */
        int right_col; /* the right margin's column; 0 when the file has no mark */
#define WT_FMT_MAX_STOPS 256
        int tab_cols[WT_FMT_MAX_STOPS]; /* the tab stops' columns, in the file's order */
        int tab_count;
    } wt_fmt;

    /** Builds the companion's path from a document's: the same path with its extension replaced by
     *  ".FMT" (appended when the name has none; a dot inside a directory name is not an
     *  extension). Returns false when the result does not fit. */
    bool wt_fmt_path_for(const char *doc_path, char *out, size_t out_size);

    /** Reads a .FMT companion. Returns false when the file cannot be read, is not the 384 bytes
     *  the original's files are, or lacks the header's 0xFA marker. */
    bool wt_fmt_load(wt_fmt *fmt, const char *path);

    /** The new-document defaults: WRITE.FMT's content, the template the original falls back to for
     *  documents without a companion (D501). */
    void wt_fmt_defaults(wt_fmt *fmt);

#ifdef __cplusplus
}
#endif

#endif