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
 * @file help.h
 * @brief RBASIC's help on the language: the help file, its topics found by name, laid out for a window, and the way
 *        back (D333).
 *
 * `RBASIC.HLP`, beside `RBASIC.EXE`, is made by `tools/rbasic/mkrbhelp.py` from `apps/rbasic/ref/`. This part reads it
 * and lays its topics out; the IDE draws them, as QBasic 1.1's help window shows them (measured): the topic's title in
 * the window's frame as "HELP: title", at its top a bar of links, `◄Contents►  ◄Index►  ◄Back►`, and a rule, then the
 * text, every link between the characters 11h and 10h (◄ ►), which QBasic draws in bright green around the link's
 * text in bright white, the rest in the window's grey on black.
 *
 * The keys, as QBasic's: F1 on a word looks it up (rbh_lookup_at()), and on a link in the help window follows it, as
 * Enter does; Shift+F1 shows Using Help (QBasic 1.1 shows that topic, not the contents); Tab and Shift+Tab move to the
 * next and the previous link (rbh_page_tab()); a letter moves to the next link that starts with it
 * (rbh_page_letter()), which in the index goes to the keywords of that letter; Alt+F1 goes back (rbh_history),
 * Ctrl+F1 and Shift+Ctrl+F1 to the next and the previous topic in the file (rbh_next(), rbh_prev()).
 *
 * Nothing here calls DOS64: the IDE reads the file and gives its bytes to rbh_open().
 */

#ifndef RBASIC_HELP_HELP_H
#define RBASIC_HELP_HELP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** A help file in memory. */
    typedef struct rbh_file rbh_file;

    /** The topics the IDE opens by themselves. */
    typedef enum
    {
        RBH_CONTENTS,    ///< The table of contents (Help menu, Contents).
        RBH_INDEX,       ///< The index (Help menu, Index).
        RBH_USING_HELP,  ///< How to use the help (Shift+F1, Help menu, Using Help).
    } rbh_special_topic;

    /** What a cell of a laid-out topic is, for its colour. */
    typedef enum
    {
        RBH_C_TEXT,     ///< Text: the help window's normal colour.
        RBH_C_HEADING,  ///< A heading, and the head of a table: bright.
        RBH_C_MARKER,   ///< A link's ◄ or ►: bright green in QBasic.
        RBH_C_LINK,     ///< A link's text: bright white in QBasic.
    } rbh_class;

    /** A link's target that is not a topic: the Back link of the bar, which goes back as Alt+F1 does. */
#define RBH_TARGET_BACK (-1)

    /** A link of a laid-out topic. */
    typedef struct
    {
        int row;     ///< The row it is on.
        int col;     ///< The column of its ◄.
        int width;   ///< Its width, the markers counted.
        int target;  ///< The topic it goes to, or RBH_TARGET_BACK.
    } rbh_link;

    /** A topic laid out for a window: rows of `width` cells, blanks to the end of each. */
    typedef struct
    {
        int       topic;       ///< The topic laid out.
        int       width;       ///< The width it was laid out for.
        int       rows;        ///< Its rows.
        uint8_t  *text;        ///< rows * width characters, in code page 437.
        uint8_t  *cls;         ///< rows * width rbh_class values.
        int       links;       ///< How many links.
        rbh_link *link;        ///< Its links, in reading order.
        int       letter[26];  ///< In the index, the row of each letter's heading, -1 for none.
    } rbh_page;

    /** A place in the help: a topic, the row at the top of the window and the cursor, for Alt+F1. */
    typedef struct
    {
        int topic;
        int top;
        int row;
        int col;
    } rbh_place;

    /** How many places Back remembers, as QBasic does. */
#define RBH_HISTORY 20

    /** The places Back goes to, the newest last. */
    typedef struct
    {
        rbh_place place[RBH_HISTORY];
        int       depth;
    } rbh_history;

    /**
     * Takes a help file's bytes (copied). NULL when they are not a help file of this version, or memory runs out.
     */
    rbh_file *rbh_open(const void *data, size_t size);

    /** Frees a help file. */
    void rbh_close(rbh_file *f);

    /** How many topics the file has; they are numbered from 0, in the order Ctrl+F1 goes through them. */
    int rbh_topics(const rbh_file *f);

    /** A topic's title, which the window's frame shows after "HELP: ". */
    const char *rbh_title(const rbh_file *f, int topic);

    /** Whether a topic is a keyword's (a statement, function, operator, metacommand or keyword), not a page. */
    bool rbh_is_keyword(const rbh_file *f, int topic);

    /** The topic a name finds, any case ("print", "LINE INPUT", "$STATIC", "?"); -1 when none does. */
    int rbh_find(const rbh_file *f, const char *name);

    /** One of the topics the IDE opens by themselves. */
    int rbh_special(const rbh_file *f, rbh_special_topic which);

    /** The next topic in the file, after the last the first (Ctrl+F1). */
    int rbh_next(const rbh_file *f, int topic);

    /** The previous topic in the file, before the first the last (Shift+Ctrl+F1). */
    int rbh_prev(const rbh_file *f, int topic);

    /**
     * F1 on a word: the topic of the word at column @p col of a line of @p len bytes (the word just left of the
     * column when the column is past its end), -1 when there is none. A word is letters, digits and periods, with a
     * `$` before it (a metacommand) and a type suffix after it; two words that are one topic's name are found
     * together, whichever the cursor is on (`LINE INPUT`, `ON ERROR`, `PRINT USING`, `END IF`); `?` is PRINT; a name
     * that starts with FN is DEF FN's. When the word is no topic's, as for a variable, QBasic shows its symbol help,
     * which is the IDE's to do.
     */
    int rbh_lookup_at(const rbh_file *f, const char *line, int len, int col);

    /** Lays a topic out for a window @p width columns wide (at least 20). NULL when memory runs out. */
    rbh_page *rbh_layout(const rbh_file *f, int topic, int width);

    /** Frees a laid-out topic. */
    void rbh_page_free(rbh_page *p);

    /** The link at a row and column, -1 for none. */
    int rbh_page_link_at(const rbh_page *p, int row, int col);

    /**
     * Tab (or Shift+Tab with @p back): the link after (before) the position, round to the first (the last); -1 when
     * the topic has no link.
     */
    int rbh_page_tab(const rbh_page *p, int row, int col, bool back);

    /** A letter typed: the next link after the position whose text starts with it, any case, round; -1 for none. */
    int rbh_page_letter(const rbh_page *p, int row, int col, char letter);

    /** Forgets every place. */
    void rbh_history_clear(rbh_history *h);

    /** Remembers the place left for another topic; the oldest goes when there are RBH_HISTORY. */
    void rbh_history_push(rbh_history *h, rbh_place place);

    /** Alt+F1: the place to go back to, false when there is none. */
    bool rbh_history_back(rbh_history *h, rbh_place *place);

#ifdef __cplusplus
}
#endif

#endif