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
 * @file diff.h
 * @brief FC's comparisons: text files line by line with resynchronisation, and binary files byte by byte.
 *
 * The text comparison is MS-DOS FC's: lines are compared in order; at a difference FC looks for the nearest place
 * where a number of lines (/nnnn, 2 by default) match again in both files, no further than its buffer of lines
 * (/LBn, 100 by default) in either. The lines in between are a set of differences, shown for each file with the last
 * line that matched before them and the first that matches after. When no place is found within the buffer, the
 * comparison stops: the files are too different.
 */

#ifndef DOS64_TEXT_DIFF_H
#define DOS64_TEXT_DIFF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <text/chars.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define FC_RESYNC_LINES 2    ///< MS-DOS FC's /nnnn by default.
#define FC_BUFFER_LINES 100  ///< MS-DOS FC's /LBn by default.
#define FC_TAB_SIZE     8

    typedef struct
    {
        bool                ignore_case;  ///< /C
        bool                white;        ///< /W: runs of blanks as one, leading and trailing ones ignored.
        bool                keep_tabs;    ///< /T: tabs are not expanded to spaces.
        bool                abbreviate;   ///< /A: only the first and last line of each set.
        bool                numbers;      ///< /N: line numbers.
        unsigned            resync;       ///< /nnnn: lines that must match again; 0 for FC_RESYNC_LINES.
        unsigned            buffer;       ///< /LBn: the most lines a set may have; 0 for FC_BUFFER_LINES.
        const nls_codepage *codepage;     ///< For bytes that are not UTF-8; NULL for 437.
    } fc_options;

    /** The lines of a file as FC compares them. */
    typedef struct
    {
        const text_line *lines;
        size_t           count;
        text_line       *keys;    ///< Each line as compared: tabs expanded, blanks packed, case folded.
        uint32_t        *hashes;  ///< Of the keys.
        char            *data;    ///< The keys' text.
    } fc_text;

    /** A set of differences: lines a_start to a_end (not included) of the first file, and so on. */
    typedef struct
    {
        size_t a_start, a_end, b_start, b_end;
    } fc_hunk;

#define FC_SAME          0
#define FC_DIFFERENT     1
#define FC_RESYNC_FAILED 2  ///< The files are too different; the last hunk is what was in the buffer.
#define FC_NO_MEMORY     3

    /** Makes the comparison keys of @p count @p lines. False when memory ran out. */
    bool fc_prepare(fc_text *text, const text_line *lines, size_t count, const fc_options *options);

    /** Frees what fc_prepare() allocated. */
    void fc_text_free(fc_text *text);

    typedef void (*fc_hunk_fn)(void *context, const fc_hunk *hunk);

    /** Compares @p a and @p b, calling @p hunk for each set of differences in order. Returns FC_*. */
    int fc_compare_text(const fc_text *a, const fc_text *b, const fc_options *options, fc_hunk_fn hunk, void *context);

    typedef void (*fc_write_fn)(void *context, const char *text, size_t length);

    /**
     * Writes a set of differences as MS-DOS FC shows it: "***** name1", its lines, "***** name2", its lines, then
     * "*****" and a blank line. Lines end with "\n".
     */
    void fc_write_hunk(const fc_hunk *hunk, const fc_text *a, const fc_text *b, const char *name_a, const char *name_b,
                       const fc_options *options, fc_write_fn write, void *context);

    /**
     * Expands the tabs of @p line to stops every @p tab_size characters into @p out (at least
     * @p line->length * @p tab_size + 1 bytes). Returns the length.
     */
    size_t text_expand_tabs(const text_line *line, unsigned tab_size, char *out);

    /** Formats a byte that differs as MS-DOS FC /B shows it: "0000001A: 41 42\n". Returns the length. */
    size_t fc_binary_line(uint64_t offset, uint8_t a, uint8_t b, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_TEXT_DIFF_H