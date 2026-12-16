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
 * @file edit.h
 * @brief 4DOS command line editing and history, without the screen.
 *
 * The editor holds the line and the cursor, and does what each editing key does to them; the shell reads the keys and
 * draws the line. The history is a list of command lines, oldest first. Recalling with Up and Down searches for lines
 * that start with what was typed, and goes round the ends of the list when wrap is set; any other key ends the search,
 * and the line shown becomes the one to match.
 *
 * The line is UTF-8: the cursor and the editing keys move over whole characters, each of which takes one cell of the
 * screen.
 */

#ifndef DOS64_SHELL_EDIT_H
#define DOS64_SHELL_EDIT_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SHELL_EDIT_MAX 512  ///< Bytes of a line, with its terminator: 511 characters, as in 4DOS.

    typedef struct
    {
        char **lines;
        size_t count;
        size_t capacity;    ///< The most lines kept; the oldest go first.
        size_t min_length;  ///< Shorter lines are not kept.
        bool   wrap;        ///< Recall goes round the ends of the list.
    } shell_history;

    void shell_history_init(shell_history *history, size_t capacity);
    void shell_history_free(shell_history *history);

    /** Keeps @p line, unless it is too short, starts with @, or is the same as the last one. */
    void shell_history_add(shell_history *history, const char *line);

    void shell_history_remove(shell_history *history, size_t index);

    typedef enum
    {
        SHELL_EDIT_CHAR,  ///< Puts the character in, or over the one at the cursor.
        SHELL_EDIT_LEFT,
        SHELL_EDIT_RIGHT,
        SHELL_EDIT_WORD_LEFT,
        SHELL_EDIT_WORD_RIGHT,
        SHELL_EDIT_HOME,
        SHELL_EDIT_END,
        SHELL_EDIT_INSERT,  ///< Ins: insert or overstrike.
        SHELL_EDIT_DELETE,  ///< Del.
        SHELL_EDIT_BACKSPACE,
        SHELL_EDIT_DELETE_WORD_LEFT,   ///< Ctrl-L.
        SHELL_EDIT_DELETE_WORD_RIGHT,  ///< Ctrl-R or Ctrl-Backspace.
        SHELL_EDIT_DELETE_TO_START,    ///< Ctrl-Home.
        SHELL_EDIT_DELETE_TO_END,      ///< Ctrl-End.
        SHELL_EDIT_CLEAR,              ///< Esc.
        SHELL_EDIT_PREVIOUS,           ///< Up.
        SHELL_EDIT_NEXT,               ///< Down.
        SHELL_EDIT_FILL,               ///< F3: the rest of the line from the last command.
        SHELL_EDIT_FORGET,             ///< Ctrl-D: removes the line recalled and shows the one before.
        SHELL_EDIT_LAST,               ///< Ctrl-E: the last line of the history.
        SHELL_EDIT_KEEP,               ///< Ctrl-K: keeps the line in the history and clears it.
    } shell_edit_action;

    typedef struct
    {
        char           text[SHELL_EDIT_MAX];
        size_t         length;
        size_t         cursor;
        bool           overstrike;
        shell_history *history;
        long           recall;  ///< The history line shown, or -1.
        bool           searching;
        char           match[SHELL_EDIT_MAX];
    } shell_editor;

    /** Starts a new, empty line; overstrike is kept from the last one. */
    void shell_editor_start(shell_editor *editor, shell_history *history);

    /** Does what @p action does; false when it could not, for a beep. SHELL_EDIT_CHAR puts in the byte @p c. */
    bool shell_editor_do(shell_editor *editor, shell_edit_action action, char c);

    /** Puts in a character of @p length UTF-8 bytes, or over the one at the cursor; false when the line is full. */
    bool shell_editor_insert(shell_editor *editor, const char *character, size_t length);

    /**
     * The cells @p length bytes of UTF-8 take on the screen: one a character, or two for the wide characters of East
     * Asian text (ideographs, kana, Hangul, full-width forms) while shell_text_set_wide() says so.
     */
    size_t shell_text_cells(const char *text, size_t length);

    /** Whether wide characters take two cells, as they do while the console shows a double-byte code page (D056). */
    void shell_text_set_wide(bool wide);

    /** Where the character after the one at @p at starts, or the one before it, in @p text of @p length bytes. */
    size_t shell_text_next(const char *text, size_t length, size_t at);
    size_t shell_text_previous(const char *text, size_t at);

    /** Puts @p text in place of the line, the cursor at its end. */
    void shell_editor_set(shell_editor *editor, const char *text);

    /**
     * Puts @p text in place of the characters from @p from to @p to, the cursor after it, as filename completion
     * does. False when the line would be too long, leaving it as it was.
     */
    bool shell_editor_replace(shell_editor *editor, size_t from, size_t to, const char *text);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SHELL_EDIT_H