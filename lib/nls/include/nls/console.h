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
 *
 * In a double-byte code page, given its pairs (nls_dbcs), a character the pairs have is shown as its lead and trail
 * byte, which the screen draws across two cells; a lead byte that is not UTF-8 is kept with the byte after it, so that
 * the pairs of code page text stay together (decision D056). Box drawing characters keep one cell, as programs that
 * draw boxes count them as one: a pair of a double-byte code page would take two.
 *
 * A letter followed by combining marks that one byte of the code page stands for (D059), such as 777's a with ogonek
 * and acute, is shown as that byte: a letter that may begin one at the end of a write is kept, with its marks, until
 * the next write shows whether more marks follow, or until the stream is flushed.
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

/// The most UTF-8 bytes nls_console_decode gives: a letter and its marks that one byte stands for.
#define NLS_CONSOLE_DECODE_MAX (3 * NLS_SEQUENCE_MAX)

    /**
     * What a write ended in the middle of: the start of a UTF-8 sequence, or a letter and the combining marks after it
     * that may go on in the next write.
     */
    typedef struct
    {
        uint8_t bytes[16];
        uint8_t count;
    } nls_utf8_stream;

    /**
     * The code page byte that shows @p character: its own, one of the glyphs of bytes 01h to 1Fh and 7Fh that every
     * DOS font has (smileys, card suits, arrows), or the nearest one.
     * @return The byte, or -1 for a character that takes no cell (a combining mark or a zero-width one).
     */
    int nls_console_byte(const nls_codepage *codepage, uint32_t character);

    /**
     * The code page bytes that show @p character: those of nls_console_byte(), or in a double-byte code page whose
     * pairs @p dbcs gives, the lead and trail byte of a character only a pair has.
     * @return The bytes put in @p out (2 bytes): 1 or 2, or 0 for a character that takes no cell.
     */
    size_t nls_console_bytes(const nls_codepage *codepage, const nls_dbcs *dbcs, uint32_t character, uint8_t *out);

    /**
     * Converts UTF-8 to code page bytes for the screen. A sequence cut short at the end of @p text, or a lead byte of
     * a double-byte code page without its trail byte, is kept in @p stream for the next call; @p out needs room for
     * @p length bytes plus those kept from the last call. @p dbcs, the pairs of a double-byte code page, may be NULL.
     * @return The bytes put in @p out.
     */
    size_t nls_console_encode(const nls_codepage *codepage, const nls_dbcs *dbcs, nls_utf8_stream *stream,
                              const char *text, size_t length, uint8_t *out);

    /**
     * Shows what @p stream kept and forgets it: a letter and its marks as nls_console_encode would, and the bytes of a
     * cut sequence as code page bytes. @p out needs room for sizeof(stream->bytes) bytes.
     * @return The bytes put in @p out.
     */
    size_t nls_console_flush(const nls_codepage *codepage, const nls_dbcs *dbcs, nls_utf8_stream *stream, uint8_t *out);

    /**
     * The UTF-8 of a code page byte typed at the keyboard, in @p out (NLS_CONSOLE_DECODE_MAX bytes at most: a byte may
     * stand for a letter and its combining marks). Returns its length.
     */
    size_t nls_console_decode(const nls_codepage *codepage, uint8_t byte, char *out);

    /**
     * The UTF-8 of a lead and a trail byte of a double-byte code page typed at the keyboard, in @p out (3 bytes at
     * most). A pair @p dbcs lacks gives '?'. Returns its length.
     */
    size_t nls_console_decode_pair(const nls_codepage *codepage, const nls_dbcs *dbcs, uint8_t lead, uint8_t trail,
                                   char *out);

    /** Bytes of the UTF-8 sequence that @p lead starts, 1 for ASCII and for bytes that start none. */
    size_t nls_utf8_sequence_length(uint8_t lead);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NLS_CONSOLE_H