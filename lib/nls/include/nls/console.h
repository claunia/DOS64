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
 * @file console.h
 * @brief The console's text: UTF-8 shown in the screen's code page, and typed code page characters given as UTF-8.
 *
 * Native programs write UTF-8 while the screen holds code page bytes. Text goes through a stream converter that keeps
 * a sequence cut between two writes until the rest comes; a byte that does not start a valid UTF-8 sequence is taken
 * as a code page byte already, so text written in the code page still shows as it did. A character the code page lacks
 * gets the nearest one it has (the letter without its accent, a straight quote, a single line instead of a double
 * one), or '?'; combining marks and zero-width characters take no cell.
 */

#ifndef DOS64_NLS_CONSOLE_H
#define DOS64_NLS_CONSOLE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <nls/codepage.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// What stands for a character the code page has nothing near to.
#define NLS_CONSOLE_UNKNOWN '?'

    /** The start of a UTF-8 sequence that a write ended in the middle of. */
    typedef struct
    {
        uint8_t bytes[4];
        uint8_t count;
    } nls_utf8_stream;

    /**
     * The code page byte that shows @p character: its own, one of the glyphs of bytes 01h to 1Fh and 7Fh that every
     * DOS font has (smileys, card suits, arrows), or the nearest one.
     * @return The byte, or -1 for a character that takes no cell (a combining mark or a zero-width one).
     */
    int nls_console_byte(const nls_codepage *codepage, uint32_t character);

    /**
     * Converts UTF-8 to code page bytes for the screen. A sequence cut short at the end of @p text is kept in
     * @p stream for the next call; @p out needs room for @p length bytes plus those kept from the last call.
     * @return The bytes put in @p out.
     */
    size_t nls_console_encode(const nls_codepage *codepage, nls_utf8_stream *stream, const char *text, size_t length,
                              uint8_t *out);

    /** Gives the bytes of a cut sequence kept in @p stream as code page bytes, at most 3, and forgets them. */
    size_t nls_console_flush(nls_utf8_stream *stream, uint8_t *out);

    /** The UTF-8 of a code page byte typed at the keyboard, in @p out (3 bytes at most). Returns its length. */
    size_t nls_console_decode(const nls_codepage *codepage, uint8_t byte, char *out);

    /** Bytes of the UTF-8 sequence that @p lead starts, 1 for ASCII and for bytes that start none. */
    size_t nls_utf8_sequence_length(uint8_t lead);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NLS_CONSOLE_H