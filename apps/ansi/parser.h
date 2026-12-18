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
 * @file parser.h
 * @brief The ANSI escape sequences the console takes, as ANSI.SYS took them, read a byte at a time.
 *
 * The CON device interprets ANSI escape sequences itself (D126), so that programs made for terminals, and those that
 * needed ANSI.SYS, colour and move about the screen with them. This parser turns the bytes written to the console into
 * actions, one for each byte, which the console carries out: a byte to show, a new attribute, a cursor position or
 * movement, an erase, saving and restoring the cursor, and the cursor position report. It knows nothing of the screen.
 *
 * It takes what ANSI.SYS took: ESC[row;colH and f, A, B, C and D, s and u, J, K, m, n with 6, and =mode h and l (and
 * the ?7 of line wrapping), with p's key reassignments read and ignored; and of later terminals' sequences, the
 * bright colours 90 to 97 and 100 to 107, the default colours 39 and 49, and the 22, 25 and 27 that undo 1, 5 and 7.
 * Any other complete sequence is read and dropped. An ESC that no '[' follows is shown, with the byte after it.
 */

#ifndef DOS64_ANSI_PARSER_H
#define DOS64_ANSI_PARSER_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define ANSI_MAX_PARAMETERS 16

    /** What the console does for a byte. */
    typedef enum
    {
        ANSI_NONE,            ///< The byte is part of a sequence: nothing yet.
        ANSI_SHOW,            ///< Show byte a (control characters as the console takes them).
        ANSI_ATTRIBUTE,       ///< Use attribute a from now on.
        ANSI_CURSOR_TO,       ///< Move the cursor to column a, row b, counted from 0 (clip to the screen).
        ANSI_CURSOR_BY,       ///< Move the cursor by a columns and b rows (clip to the screen).
        ANSI_SAVE_CURSOR,     ///< Remember where the cursor is.
        ANSI_RESTORE_CURSOR,  ///< Put the cursor back where it was remembered.
        ANSI_ERASE_DISPLAY,   ///< Erase a: 0 from the cursor to the end, 1 from the start to it, 2 all and go home.
        ANSI_ERASE_LINE,      ///< Erase in the cursor's line a: 0 from it to the end, 1 from the start to it, 2 all.
        ANSI_REPORT_CURSOR,   ///< Answer with ESC[row;colR as typed keys, counted from 1.
        ANSI_SET_MODE,        ///< Mode a (ESC[=a h; 7 is line wrapping) on.
        ANSI_RESET_MODE,      ///< Mode a off.
    } ansi_kind;

    typedef struct
    {
        ansi_kind kind;
        int32_t   a, b;
    } ansi_action;

    /** The parser: where it is in a sequence, and the attributes the colour sequences build. */
    typedef struct
    {
        uint8_t  state;  ///< Plain text, after ESC, or in a sequence.
        uint8_t  private_mark;
        uint8_t  count;   ///< Parameters given so far.
        bool     digits;  ///< The current parameter has digits.
        uint16_t parameters[ANSI_MAX_PARAMETERS];
        bool     in_string;  ///< Inside a quoted string of a key reassignment.
        uint8_t  pending;    ///< The byte after a lone ESC, which shows next.
        bool     has_pending;
        uint8_t  attribute;   ///< The attribute the last colour sequence gave.
        uint8_t  foreground;  ///< Its colours before reverse and conceal, with intensity and blink.
        uint8_t  background;
        bool     reverse, conceal;
    } ansi_parser;

    /** A parser in plain text. */
    void ansi_init(ansi_parser *parser);

    /**
     * Reads @p byte, written with @p attribute the attribute in use, and gives what to do in @p action. Returns true
     * when the byte after a lone ESC is waiting: call ansi_pending() for it, as each call gives one action.
     */
    bool ansi_feed(ansi_parser *parser, uint8_t byte, uint8_t attribute, ansi_action *action);

    /** The byte waiting after a lone ESC, to show. */
    void ansi_pending(ansi_parser *parser, ansi_action *action);

    /** Whether the parser is in plain text, so that bytes without ESC can be shown as they are. */
    bool ansi_idle(const ansi_parser *parser);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_ANSI_PARSER_H