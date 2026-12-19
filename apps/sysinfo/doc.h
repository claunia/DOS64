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
 * @file doc.h
 * @brief SYSINFO's pages as documents: headings, names with values, text, tables and bars, laid out in lines of a
 * given width, the same for the screen and the report.
 */

#ifndef DOS64_SYSINFO_DOC_H
#define DOS64_SYSINFO_DOC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum
    {
        DOC_HEADING,
        DOC_PAIR,   ///< A name and its value.
        DOC_TEXT,   ///< A paragraph, wrapped.
        DOC_TABLE,  ///< The headings of a table, separated by tabs; one starting with '>' is aligned to the right.
        DOC_ROW,    ///< A row of the table before it, its cells separated by tabs.
        DOC_BAR,    ///< A name, and a bar of value out of maximum with a text.
        DOC_BLANK,
    } doc_kind;

    typedef struct
    {
        doc_kind kind;
        char    *name;             ///< Heading, pair's name, text, table headings, row, bar's name.
        char    *value;            ///< Pair's value, bar's text.
        uint64_t amount, maximum;  ///< Bars.
    } doc_item;

    typedef struct
    {
        doc_item *items;
        size_t    count, capacity;
    } doc;

    void doc_init(doc *d);
    void doc_free(doc *d);

    void doc_heading(doc *d, const char *title);
    void doc_pair(doc *d, const char *name, const char *format, ...) __attribute__((format(printf, 3, 4)));
    void doc_text(doc *d, const char *format, ...) __attribute__((format(printf, 2, 3)));
    void doc_table(doc *d, const char *headings);
    void doc_row(doc *d, const char *format, ...) __attribute__((format(printf, 2, 3)));
    void doc_bar(doc *d, const char *name, uint64_t amount, uint64_t maximum, const char *format, ...)
        __attribute__((format(printf, 5, 6)));
    void doc_blank(doc *d);

    /** What a line laid out is, for the screen to draw it in its colours. */
    typedef enum
    {
        LINE_HEADING,
        LINE_PAIR,  ///< split: where the value starts.
        LINE_TEXT,
        LINE_TABLE_HEADING,
        LINE_ROW,
        LINE_BAR,  ///< split: where the bar starts, width cells of it; amount and maximum.
        LINE_BLANK,
    } line_kind;

    typedef struct
    {
        line_kind kind;
        char     *text;  ///< The whole line, as the report writes it.
        int       split;
        int       width;  ///< A bar's cells.
        uint64_t  amount, maximum;
    } doc_line;

    typedef struct
    {
        doc_line *lines;
        size_t    count, capacity;
    } doc_lines;

    /** Lays the document out in lines of at most @p width characters. */
    void doc_layout(const doc *d, int width, doc_lines *out);
    void doc_lines_free(doc_lines *lines);

    /** The bar of a bar line, as the report writes it: '#' for what is done and '.' for the rest. */
    void doc_bar_text(uint64_t amount, uint64_t maximum, int width, char *out);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SYSINFO_DOC_H