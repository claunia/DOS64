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
 * @file helpview.h
 * @brief The help window without its screen: the topic shown, its cursor, its selection and the way back (D336).
 *
 * QBasic 1.1's help window, as it was measured, is a window of text with a cursor: the arrows, Home, End, PgUp and
 * PgDn move it and scroll the topic, Shift with them selects (whole rows across rows, as the editor selects lines),
 * Tab and Shift+Tab put it on the next and the previous link (on the link's first letter, after its ◄), a letter on
 * the next link that starts with it, Enter and F1 follow the link it is on, or look up the word it is on. A topic is
 * shown from its top with the cursor on its first link; Alt+F1 goes back to the topics seen before, each from its top
 * again, as QBasic does. The IDE (ide/) draws an rbe_help and gives it the keys; this part lays topics out through
 * help/help.h and is tested on the host.
 */

#ifndef RBASIC_EDIT_HELPVIEW_H
#define RBASIC_EDIT_HELPVIEW_H

#include <stdbool.h>
#include <stddef.h>

#include "help/help.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** The help window's state. */
    typedef struct
    {
        const rbh_file *file;
        rbh_page       *page;      ///< The topic laid out, NULL before the first.
        int             width;     ///< The width topics are laid out for.
        int             rows;      ///< The rows of text the window shows, which the IDE sets as it lays it out.
        int             top;       ///< The page's row at the window's top.
        int             row, col;  ///< The cursor, in the page.
        bool            marking;   ///< A selection runs from the anchor to the cursor.
        int             anchor_row, anchor_col;
        rbh_history     history;
    } rbe_help;

    void rbe_help_init(rbe_help *h, const rbh_file *file, int width);
    /** Frees the topic laid out; the file is the caller's. */
    void rbe_help_free(rbe_help *h);

    /** The topic shown, -1 for none. */
    int rbe_help_topic(const rbe_help *h);

    /**
     * Shows @p topic from its top, the cursor on its first link, and remembers the topic left for Alt+F1. False when
     * it cannot be laid out.
     */
    bool rbe_help_show(rbe_help *h, int topic);
    /** Alt+F1: the topic seen before, from its top. False when there is none. */
    bool rbe_help_back(rbe_help *h);

    /** Moves the cursor to a place of the page, selecting from where it was with @p select; the window follows it. */
    void rbe_help_goto(rbe_help *h, int row, int col, bool select);
    /** The arrows. */
    void rbe_help_move(rbe_help *h, int rows, int cols, bool select);
    /** PgDn (@p pages 1) and PgUp (-1): the window and the cursor a window's rows on. */
    void rbe_help_page(rbe_help *h, int pages, bool select);
    /** Scrolls the window without moving the cursor's place in it, as Ctrl+Up and Ctrl+Down. */
    void rbe_help_scroll(rbe_help *h, int rows);

    /** Tab and Shift+Tab: the cursor on the next or the previous link. False when the topic has none. */
    bool rbe_help_tab(rbe_help *h, bool back);
    /** A letter: the cursor on the next link that starts with it. False when none does. */
    bool rbe_help_letter(rbe_help *h, char letter);

    /**
     * Enter and F1: the topic of the link the cursor is on, RBH_TARGET_BACK for the Back link, or the topic of the
     * word it is on; -1 for none.
     */
    int  rbe_help_target(const rbe_help *h);
    /** Follows rbe_help_target(): shows its topic, or goes back. False when there is nothing to follow. */
    bool rbe_help_follow(rbe_help *h);

    /**
     * The selection: from row r0 to row r1; within one row from column c0 to c1 (excluded), whole rows otherwise
     * (@p rows). False when none.
     */
    bool  rbe_help_selection(const rbe_help *h, int *r0, int *c0, int *r1, int *c1, bool *rows);
    /** Whether a cell of the page is selected. */
    bool  rbe_help_selected(const rbe_help *h, int row, int col);
    /**
     * The selected text from malloc(), for the clipboard: rows each ending in '\n' and without their trailing blanks,
     * or the text within a row; the links' arrows are left out. NULL when nothing is selected.
     */
    char *rbe_help_copy(const rbe_help *h, size_t *len);

#ifdef __cplusplus
}
#endif

#endif