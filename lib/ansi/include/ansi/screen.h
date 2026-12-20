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
 * @file screen.h
 * @brief The screens of LOCK and LOGIN: text with ANSI's colours and cursor movements, and a field for a password.
 *
 * LOCK.TXT, LOCK.ERR, LOGIN.TXT and LOGIN.ERR are text in the code page in use with the escape sequences ANSI.SYS
 * takes, as DR-DOS 6's were, so that its screens can be used. They are drawn into the screen's cells with lib/ansi's
 * parser, whether ANSI.SYS is loaded or not (D240). The password's field, 12 cells showing a star for each character,
 * is where the text says <PASSWORD>, in the colours that word is written in, or after the text in reverse colours.
 * This uses DOS64's system calls: the programs compile it; the library target has the parser only.
 */

#ifndef DOS64_ANSI_SCREEN_H
#define DOS64_ANSI_SCREEN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define ANSI_SCREEN_FIELD 12            ///< Characters of the field.
#define ANSI_SCREEN_MARK  "<PASSWORD>"  ///< Where the field is.

    /** A screen drawn on: its cells, the cursor, and where the field is. */
    typedef struct
    {
        uint16_t *cells;
        unsigned  columns, rows;
        unsigned  row, column;
        uint8_t   attribute;
        bool      wrap;
        unsigned  saved_row, saved_column;
        bool      has_field;
        unsigned  field_row, field_column;
        uint8_t   field_attribute;

        // The last characters shown, to find ANSI_SCREEN_MARK.
        char     recent[sizeof(ANSI_SCREEN_MARK) - 1];
        unsigned recent_row[sizeof(ANSI_SCREEN_MARK) - 1], recent_column[sizeof(ANSI_SCREEN_MARK) - 1];
        uint8_t  recent_attribute[sizeof(ANSI_SCREEN_MARK) - 1];
    } ansi_screen;

    /** Sets a text mode, when the screen is in a graphics one, and its cells up; false without the memory. */
    bool ansi_screen_open(ansi_screen *s);

    /** Clears the screen, puts the cursor at its top and lets the cells go. */
    void ansi_screen_close(ansi_screen *s);

    /** Draws a screen's text over what the screen shows, and shows it. */
    void ansi_screen_draw(ansi_screen *s, const char *text, size_t length);

    /** Reads a password into the field until Enter, at most ANSI_SCREEN_FIELD characters into @p out. */
    void ansi_screen_read(const ansi_screen *s, char out[ANSI_SCREEN_FIELD + 1]);

    /** Waits for Enter, as the error screens ask. */
    void ansi_screen_wait_enter(const ansi_screen *s);

    /**
     * A screen's text: the file @p name in @p directory (with its last backslash, or empty), or @p fallback when it is
     * missing. The caller frees it.
     */
    char *ansi_screen_load(const char *directory, const char *name, const char *fallback, size_t *length);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_ANSI_SCREEN_H