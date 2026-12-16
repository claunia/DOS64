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
 * @file page.h
 * @brief MORE's pages: lines cut into screen rows and the switches that change them.
 *
 * The console moves to the next row as soon as a row is full, as the BIOS's teletype output did, so a row that fills
 * the screen's width must not be followed by a new line too, or MORE would count one row less than it shows.
 */

#ifndef DOS64_TEXT_PAGE_H
#define DOS64_TEXT_PAGE_H

#include <stdbool.h>
#include <stddef.h>

#include <text/chars.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define MORE_TAB_SIZE 8

    /** A screen row: its text and whether it fills the width, so that the cursor is already on the next row. */
    typedef void (*more_row_fn)(void *context, const char *text, size_t length, bool full);

    /**
     * Cuts @p line into rows of @p width characters, with tabs expanded to stops every @p tab_size characters
     * (0 leaves them as they are), and calls @p row for each. An empty line is one empty row. Returns the rows.
     */
    size_t more_rows(const text_line *line, unsigned width, unsigned tab_size, more_row_fn row, void *context);

    /** MORE's command line: Windows NT's switches, which MS-DOS's lacks, and the files. */
    typedef struct
    {
        bool          extended;    ///< /E: the prompt shows how far through the text the page is.
        bool          clear;       ///< /C: clears the screen before each page.
        bool          form_feeds;  ///< /P: a form feed starts a new page.
        bool          squeeze;     ///< /S: runs of blank lines show as one.
        unsigned      tab_size;    ///< /Tn: tab stops; MORE_TAB_SIZE when not given.
        unsigned long skip;        ///< +n: lines of the first file not shown.
        bool          help;        ///< /?
        char        **files;       ///< Not owned: pointers into argv.
        size_t        file_count;
        const char   *bad;  ///< The argument that is not valid, if any.
    } more_options;

    /** Reads MORE's arguments (argv[1] on). False with bad set for an unknown switch; files must be freed. */
    bool more_parse(int argc, char **argv, more_options *options);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_TEXT_PAGE_H