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
 * @file buffer.h
 * @brief The text EDIT works on: lines of UTF-8, undo and redo, search and replace, loading and saving.
 *
 * A buffer is an array of lines, each its own UTF-8 bytes of any length, so that a change costs what its line
 * costs and large files load in one pass. Files are read in the encoding they are in (a DOS code page, UTF-8 or
 * UTF-16, by their byte order mark or their bytes) and written back in it, with the line endings they had (CR LF, LF
 * or CR). Every change is recorded for undo and redo; typing and deleting characters one after another make one
 * change.
 *
 * In a double-byte code page (932, 936, 949 and 950) a lead and a trail byte are one character, read and written
 * with the pairs registered with nls_dbcs_register(). On such a screen the characters that are pairs take two cells,
 * as the console draws them (decision D056); columns count cells.
 */

#ifndef DOS64_EDITOR_BUFFER_H
#define DOS64_EDITOR_BUFFER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <nls/codepage.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** How lines end in the file. */
    typedef enum
    {
        ED_EOL_CRLF,  ///< DOS.
        ED_EOL_LF,    ///< Unix.
        ED_EOL_CR,    ///< Classic Mac OS.
    } ed_eol;

    /** What the file's bytes are. */
    typedef enum
    {
        ED_ENCODING_CODEPAGE,  ///< A DOS code page, one byte a character, or two for the pairs of double-byte ones.
        ED_ENCODING_UTF8,      ///< UTF-8 without a byte order mark.
        ED_ENCODING_UTF8_BOM,  ///< UTF-8 starting with EF BB BF.
        ED_ENCODING_UTF16LE,   ///< UTF-16, little endian, with its byte order mark.
        ED_ENCODING_UTF16BE,   ///< UTF-16, big endian, with its byte order mark.
    } ed_encoding;

    /** A place in the text: a line, and a byte offset in its UTF-8. */
    typedef struct
    {
        size_t line, offset;
    } ed_pos;

    typedef struct
    {
        char  *text;  ///< UTF-8, not terminated.
        size_t length, capacity;
    } ed_line;

    typedef struct ed_change ed_change;

    typedef struct
    {
        ed_line            *lines;
        size_t              count, capacity;  ///< Lines: there is always at least one.
        ed_eol              eol;
        bool                final_eol;  ///< The last line ends with a line ending.
        ed_encoding         encoding;
        const nls_codepage *codepage;  ///< ED_ENCODING_CODEPAGE's.
        bool                modified;  ///< Changed since it was loaded, saved or marked unmodified.

        ed_change *undo, *redo;  ///< The changes, most recent first.
        size_t     undo_bytes;   ///< What the undo history holds; the oldest changes go past ED_UNDO_LIMIT.
        unsigned   group;        ///< Nonzero while changes are being grouped into one.
        unsigned   next_group;
        bool       merge;        ///< The last change may take the next character typed or deleted.
        size_t     clean_depth;  ///< How many changes back the text was saved; SIZE_MAX when out of reach.
        size_t     depth;        ///< Changes that can be undone.
    } ed_buffer;

#define ED_UNDO_LIMIT ((size_t)64 << 20)

    /** An empty buffer, of one empty line, whose file would be @p codepage text with CR LF. False without memory. */
    bool ed_init(ed_buffer *buffer, const nls_codepage *codepage);
    void ed_free(ed_buffer *buffer);

    /**
     * Replaces the text with a file's bytes. The encoding comes from a byte order mark, else UTF-8 when the bytes are
     * valid UTF-8 with some above 7Fh, else @p codepage, whose pairs are the registered ones when it is a double-byte
     * one; the line ending is the commonest one; a Ctrl+Z at the end is dropped. The history is cleared. False without
     * memory.
     */
    bool ed_load(ed_buffer *buffer, const uint8_t *data, size_t size, const nls_codepage *codepage);

    /**
     * The file's bytes, from malloc, in the buffer's encoding and line ending; @p lost counts the characters its code
     * page has not, written as NLS_REPLACEMENT_BYTE. NULL without memory.
     */
    uint8_t *ed_save(const ed_buffer *buffer, size_t *size, size_t *lost);

    /** Inserts UTF-8 text, '\n' between lines, at @p at; where it ends goes to @p end. False without memory. */
    bool ed_insert(ed_buffer *buffer, ed_pos at, const char *text, size_t length, ed_pos *end);

    /** Deletes from @p from to @p to, which may be either way round. False without memory. */
    bool ed_delete(ed_buffer *buffer, ed_pos from, ed_pos to);

    /** The text from @p from to @p to, '\n' between lines, terminated, from malloc. NULL without memory. */
    char *ed_text(const ed_buffer *buffer, ed_pos from, ed_pos to, size_t *length);

    /**
     * Groups the changes until ed_group_end() into one for undo, such as a Replace All or a paste. Groups do not nest:
     * an inner begin is ignored.
     */
    void ed_group_begin(ed_buffer *buffer);
    void ed_group_end(ed_buffer *buffer);

    /** Ends the change typing makes, so that the next character starts another, as after moving the cursor. */
    void ed_break_merge(ed_buffer *buffer);

    /** Undoes or redoes the last change; where the cursor goes to @p cursor. False when there is none. */
    bool ed_undo(ed_buffer *buffer, ed_pos *cursor);
    bool ed_redo(ed_buffer *buffer, ed_pos *cursor);
    bool ed_can_undo(const ed_buffer *buffer);
    bool ed_can_redo(const ed_buffer *buffer);

    /** Marks the text as saved: undoing back to here leaves it unmodified. */
    void ed_mark_saved(ed_buffer *buffer);

    // ----- Moving through the text

    /** Compares two places: negative, 0 or positive. */
    int ed_pos_compare(ed_pos a, ed_pos b);

    /** The next and previous characters' offsets in a line, past UTF-8 sequences. */
    size_t ed_next_char(const ed_line *line, size_t offset);
    size_t ed_prev_char(const ed_line *line, size_t offset);

    /** The start of the next and previous words, across lines. */
    ed_pos ed_next_word(const ed_buffer *buffer, ed_pos at);
    ed_pos ed_prev_word(const ed_buffer *buffer, ed_pos at);

    /**
     * The cells a character takes on a screen showing @p screen: two for those a double-byte code page has as a pair
     * (with the registered pairs), else one. NULL for @p screen counts one a character.
     */
    size_t ed_cells(const nls_codepage *screen, uint32_t character);

    /** The screen column of @p offset in a line, tabs every @p tab columns, characters as wide as ed_cells() says. */
    size_t ed_column(const ed_line *line, size_t offset, unsigned tab, const nls_codepage *screen);

    /**
     * The offset at screen column @p column, or the line's end; inside a tab or the second cell of a wide character,
     * the character's own offset.
     */
    size_t ed_offset_at(const ed_line *line, size_t column, unsigned tab, const nls_codepage *screen);

    // ----- Search

#define ED_FIND_CASE     0x01  ///< Match case.
#define ED_FIND_WORD     0x02  ///< Whole words only.
#define ED_FIND_BACKWARD 0x04  ///< Towards the start.
#define ED_FIND_WRAP     0x08  ///< Go on from the other end.

    /**
     * Finds @p pattern, one line of UTF-8, from @p from: forward, the first match starting at or after it; backward,
     * the last one starting before it. Its start and end go to @p start and @p end.
     */
    bool ed_find(const ed_buffer *buffer, const char *pattern, ed_pos from, unsigned flags, ed_pos *start, ed_pos *end);

    /** Replaces every match of @p pattern, as one change for undo. How many it replaced; -1 without memory. */
    long ed_replace_all(ed_buffer *buffer, const char *pattern, const char *replacement, unsigned flags);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_EDITOR_BUFFER_H