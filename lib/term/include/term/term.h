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
 * @file term.h
 * @brief A terminal emulator: the screen an xterm, VT100 or ANSI terminal would show for the bytes a host sends.
 *
 * TELNET shows a host's programs with it. The bytes are UTF-8 text with xterm's control sequences, the subset that
 * the "xterm", "vt100" and "ansi" terminal descriptions use: cursor movement and positioning, erasing (with the
 * current background, as xterm's "bce"), inserting and deleting characters and lines, scrolling regions, the
 * alternate screen, tab stops, origin mode, line wrapping, insert mode, the 16 colours with bold, underline, blink,
 * reverse and invisible (256 colours and true colour come down to the nearest of the 16), DEC's line drawing set,
 * saving and restoring the cursor, and the answers to device attribute and status requests, which the caller sends
 * back. Anything else is read and dropped: window titles, mouse modes, bracketed paste. Cells hold Unicode
 * characters; showing them in a code page is the caller's. Rows changed since term_clean() are marked dirty.
 */

#ifndef DOS64_TERM_TERM_H
#define DOS64_TERM_TERM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define TERM_MAX_PARAMETERS 16
#define TERM_REPLY_MAX      128

    /// A cell's attributes.
#define TERM_BOLD      0x01
#define TERM_UNDERLINE 0x02
#define TERM_BLINK     0x04
#define TERM_REVERSE   0x08
#define TERM_INVISIBLE 0x10

    /** One character cell: colours 0 to 15 in ANSI's order (black, red, green, yellow, blue, magenta, cyan, white,
     *  then the bright ones). */
    typedef struct
    {
        uint32_t character;
        uint8_t  foreground;
        uint8_t  background;
        uint8_t  attributes;
    } term_cell;

    /** The cursor and what DECSC saves with it. */
    typedef struct
    {
        int     x, y;
        bool    wrap_pending;  ///< The last column was written: the next character goes to the next line.
        uint8_t foreground, background, attributes;
        uint8_t charsets[2];  ///< G0 and G1: 'B' for ASCII, '0' for DEC's line drawing.
        uint8_t shift;        ///< Which of them is in use.
        bool    origin;       ///< Positions count from the scrolling region's top.
    } term_cursor;

    typedef struct
    {
        int        columns, rows;
        term_cell *cells;  ///< The screen shown: main or alternate.
        term_cell *main;   ///< columns * rows each.
        term_cell *alternate;
        bool       on_alternate;
        bool      *dirty;  ///< Per row.

        term_cursor cursor, saved, saved_main;
        int         top, bottom;  ///< The scrolling region, rows counted from 0, both included.
        bool        autowrap, insert, newline_mode;
        bool        application_cursor;  ///< DECCKM: the arrows send ESC O A rather than ESC [ A.
        bool        application_keypad;
        bool        cursor_visible;
        uint8_t    *tabs;  ///< One byte per column: a tab stop.
        uint32_t    last;  ///< The last character shown, for REP.
        unsigned    bells;

        uint8_t default_foreground, default_background;

        // The parser.
        uint8_t  state;
        uint8_t  private_mark;  ///< '?', '>', '=' or '<' at a sequence's start.
        uint8_t  intermediate;  ///< The last byte of 0x20 to 0x2F in a sequence.
        uint8_t  designate;     ///< The G set an ESC ( or ESC ) names.
        uint8_t  count;
        bool     digits;
        uint32_t parameters[TERM_MAX_PARAMETERS];
        uint32_t utf8;  ///< A UTF-8 character being read, and the bytes it still needs.
        uint8_t  utf8_needed;

        char   reply[TERM_REPLY_MAX];  ///< Answers to the host, for term_take_reply().
        size_t reply_length;
    } term;

    /** Keys whose bytes depend on the terminal's modes, for term_key(). */
    typedef enum
    {
        TERM_KEY_UP,
        TERM_KEY_DOWN,
        TERM_KEY_RIGHT,
        TERM_KEY_LEFT,
        TERM_KEY_HOME,
        TERM_KEY_END,
        TERM_KEY_INSERT,
        TERM_KEY_DELETE,
        TERM_KEY_PAGE_UP,
        TERM_KEY_PAGE_DOWN,
        TERM_KEY_F1,  ///< To TERM_KEY_F12.
        TERM_KEY_F12 = TERM_KEY_F1 + 11,
    } term_key_code;

    /**
     * A terminal of @p columns by @p rows, cleared, in white on black: false when memory is short. term_free() frees
     * it.
     */
    bool term_init(term *terminal, int columns, int rows);
    void term_free(term *terminal);

    /** Back to the state term_init() gives, as ESC c asks: the screen cleared. */
    void term_reset(term *terminal);

    /** Reads @p length bytes from the host. */
    void term_write(term *terminal, const void *data, size_t length);

    /** Takes the answers the host asked for, at most @p size bytes: how many there were. */
    size_t term_take_reply(term *terminal, char *out, size_t size);

    /** Row @p row's cells. */
    const term_cell *term_row(const term *terminal, int row);

    /** Marks every row clean, once the caller has shown them. */
    void term_clean(term *terminal);

    /** Marks every row dirty, for the caller to show them all again. */
    void term_touch(term *terminal);

    /** Writes the bytes key @p key sends in the terminal's modes to @p out: how many, at most 8. */
    size_t term_key(const term *terminal, term_key_code key, char out[8]);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_TERM_TERM_H