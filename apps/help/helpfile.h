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
 * @file helpfile.h
 * @brief HELP.HLP, the help that HELP shows (D193): its topics, their pages and lines, and the links in them.
 *
 * The file is text: "DOS64 HELP 1", then each topic as tools/help/mkhelp.py wrote it from apps/help/topics: a
 * ".topic" line with its names, a ".title" line, its main page's lines, and ".page" lines starting its other pages.
 * A line that starts with two dots shows one; "<<" shows "<", and "<NAME>" is a link to topic NAME.
 */

#ifndef DOS64_HELP_HELPFILE_H
#define DOS64_HELP_HELPFILE_H

#include <stdbool.h>
#include <stddef.h>

#define HELP_LINE_MAX 128  ///< Bytes of a line as shown, with its terminator.
#define HELP_LINKS    16   ///< Links of a line.

typedef struct
{
    const char *name;   ///< "" for the main page.
    size_t      first;  ///< Its first line in the book's lines.
    size_t      count;
} help_page;

typedef struct
{
    char      **names;  ///< Upper case.
    size_t      name_count;
    const char *title;
    help_page  *pages;
    size_t      page_count;
} help_topic;

typedef struct
{
    char       *text;  ///< The file, which the lines and names point into.
    char      **lines;
    size_t      line_count;
    help_topic *topics;  ///< By their first name, as the file has them.
    size_t      topic_count;
} help_book;

/** A link in a line as shown: its columns and the topic it goes to. */
typedef struct
{
    int  column, width;
    char target[32];
} help_link;

/**
 * Reads HELP.HLP's @p length bytes, which the book keeps and frees, and takes apart in place: false when they are not
 * a help file, or memory is short.
 */
bool help_parse(char *text, size_t length, help_book *book);

void help_free(help_book *book);

/** The topic with name @p name, in any case, or NULL. */
const help_topic *help_find(const help_book *book, const char *name);

/** The index of @p topic in the book. */
size_t help_index(const help_book *book, const help_topic *topic);

/**
 * Line @p line of the book as shown, in @p out of HELP_LINE_MAX bytes, and its links, at most HELP_LINKS, in @p
 * links: how many.
 */
size_t help_render(const help_book *book, size_t line, char *out, help_link *links);

#endif  // DOS64_HELP_HELPFILE_H