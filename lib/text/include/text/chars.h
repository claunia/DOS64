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
 * @file chars.h
 * @brief Characters of text files and lines read from them, shared by MORE, FIND, SORT and FC.
 *
 * Text files are UTF-8, or bytes of the active code page where they are not valid UTF-8, so files written by DOS
 * programs and by DOS64's own read the same. Lines end at a line feed, with a carriage return before it dropped; a
 * Ctrl-Z ends the text, as in DOS, when asked.
 */

#ifndef DOS64_TEXT_CHARS_H
#define DOS64_TEXT_CHARS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <nls/codepage.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define TEXT_EOF_CHAR 0x1A  ///< Ctrl-Z, which ends a DOS text file.

    /** A line of text, without its end. */
    typedef struct
    {
        const char *text;
        size_t      length;
    } text_line;

    /**
     * Decodes the character at @p text (@p length bytes, at least 1): a valid UTF-8 sequence, or else one byte of
     * @p codepage (code page 437 when NULL). @p used gets the bytes taken.
     */
    uint32_t text_decode(const char *text, size_t length, const nls_codepage *codepage, size_t *used);

    /** The characters in @p length bytes of @p text, as text_decode() counts them. */
    size_t text_char_count(const char *text, size_t length);

    /** Bytes taken by the first @p characters characters of @p text, or @p length when there are fewer. */
    size_t text_skip_chars(const char *text, size_t length, size_t characters);

    /** A character without regard to its case: upper case, as DOS compares. */
    uint32_t text_fold(uint32_t character);

    /**
     * The collating weight of a character, as a country's collating table gives one: case is ignored and Latin letters
     * with accents weigh as their base letters (É as E, ß as S), other characters by their folded value.
     */
    uint32_t text_collate(uint32_t character);

    /** Reads up to @p bytes into @p buffer; returns the bytes read, 0 at the end, or a negative error. */
    typedef long (*text_read_fn)(void *context, void *buffer, size_t bytes);

    /** Reads lines from a source of any size, one at a time. */
    typedef struct
    {
        text_read_fn  read;
        void         *context;
        bool          ctrl_z;  ///< Stop at a Ctrl-Z.
        bool          ended;
        bool          failed;  ///< A read failed, or memory ran out.
        char         *buffer;
        size_t        start, end, size;
        unsigned long number;  ///< The number of the last line read, from 1.
    } text_reader;

    /** Starts reading lines through @p read; @p ctrl_z stops at a Ctrl-Z. */
    void text_reader_init(text_reader *reader, text_read_fn read, void *context, bool ctrl_z);

    /**
     * The next line: true with @p line set until the next call, false at the end of the text (or when reading
     * failed: see failed). A last line without a line feed counts; an empty text has no lines.
     */
    bool text_reader_next(text_reader *reader, text_line *line);

    /** Frees what the reader holds. */
    void text_reader_free(text_reader *reader);

    /** A whole text in memory and its lines. */
    typedef struct
    {
        char      *data;
        size_t     size;
        text_line *lines;
        size_t     count;
    } text_file;

    /**
     * Reads everything from @p read and splits it into lines, stopping at a Ctrl-Z when @p ctrl_z. False when memory
     * ran out or a read failed; the text is then empty.
     */
    bool text_file_read(text_file *file, text_read_fn read, void *context, bool ctrl_z);

    /** Splits @p size bytes of @p data, which the text_file takes over (malloc()ed), into lines. */
    bool text_file_split(text_file *file, char *data, size_t size, bool ctrl_z);

    /** Frees a text read by text_file_read() or text_file_split(). */
    void text_file_free(text_file *file);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_TEXT_CHARS_H