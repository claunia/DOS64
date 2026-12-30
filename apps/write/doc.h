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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file doc.h
 * @brief WRITE.APP's document model: GEM Write's .DOC bytes in memory, as the original keeps them.
 *
 * The document is the byte stream of GEM Write's .DOC file, held in memory byte for byte (the
 * original's own master buffer was verified to be byte-identical to the file): plain ASCII
 * pre-wrapped at the display width, CR-LF line ends, the 0x14 paragraph-end symbol before each
 * paragraph's last CR-LF, the 0x00 blank character, and the attribute symbols 0x12, 0x1D and 0x1F
 * as single-byte toggles. Bytes 0x01-0x1F are zero-width: they take no cell on the display, so the
 * cursor moves over cells and never lands on them, as the original's cursor does.
 *
 * A display line is the bytes between two line breaks. A cell is one 0x00 or printable byte; the
 * zero-width bytes before it attach to it, and a cluster — a zero-width run plus its cell — is what
 * the cursor moves over. The cursor rests at cluster boundaries and at line ends, never inside a
 * zero-width run.
 *
 * The display width is measured per character, as the original's own proportional width table does:
 * the app gives each byte's advance through the advance callback (pixels), and the column functions
 * below sum them; without a callback they count cells, which the native tests rely on.
 */

#ifndef WRITE_DOC_H
#define WRITE_DOC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** A display line: its content bytes are buf[start..end), end at the line break or the buffer's
     *  end. */
    typedef struct
    {
        size_t start, end;
    } wt_line;

    typedef struct
    {
        uint8_t *buf;     /* the document's bytes, as the .DOC file holds them */
        size_t   len;
        size_t   cap;
        size_t   cursor;  /* byte offset, always at a cluster boundary or a line end */
        char     path[128]; /* the file it was loaded from; "" while untitled */
        int      top;     /* the first visible display line */
        bool     symbols; /* Ctrl+F3: the attribute symbols show as glyphs and every byte is a cell */
        size_t   sel_anchor; /* WT_SEL_NONE when there is no selection */
        bool     sel_fixed;  /* the selection no longer follows the cursor */
        size_t   sel_start, sel_end; /* the fixed selection's range */
        /** A byte's display width, in the app's units (pixels with a per-character measurement,
         *  cells without). NULL: one unit a cell byte, none a zero-width byte. */
        int    (*advance)(uint8_t byte, void *ctx);
        void    *advance_ctx;
    } wt_doc;

    #define WT_SEL_NONE ((size_t)-1)

    /* The attribute bits, as the toggle bytes' meaning: 0x12 bold, 0x1D italic, 0x1F underline. */
    #define WT_ATTR_BOLD      0x01u
    #define WT_ATTR_ITALIC    0x02u
    #define WT_ATTR_UNDERLINE 0x04u
    #define WT_ATTR_ALL       0x07u

    void wt_doc_init(wt_doc *d);
    void wt_doc_free(wt_doc *d);

    /** Replaces the document with the file's bytes, cut at the first 0x1A (the .DOC padding is 0x1A
     *  to a multiple of 128 bytes). Returns false when the file cannot be read. */
    bool wt_doc_load(wt_doc *d, const char *path);

    /** Empties the document, as File > New does. */
    void wt_doc_clear(wt_doc *d);

    /** The number of display lines; the trailing remainder always counts, even empty. */
    int wt_doc_line_count(const wt_doc *d);

    /** The idx-th display line, 0-based. Returns false when idx is past the last. */
    bool wt_doc_line_at(const wt_doc *d, int idx, wt_line *out);

    /** The display line holding the byte offset off (off at a line's end belongs to that line), and
     *  its 0-based index. */
    int wt_doc_line_of(const wt_doc *d, size_t off, wt_line *out);

    /** True when the byte takes a cell on the display: 0x00 (the blank character) or printable.
     *  Bytes 0x01-0x1F are zero-width. */
    bool wt_byte_is_cell(uint8_t b);

    /** The display width of the bytes before a byte offset within its line, in the app's units:
     *  the sum of their advances (pixels with a per-character measurement, cells without). */
    int wt_doc_col_of(const wt_doc *d, const wt_line *ln, size_t off);

    /** The byte offset of a line's display width position — the cluster whose cell contains it —
     *  clamped to the line's end. */
    size_t wt_doc_offset_of(const wt_doc *d, const wt_line *ln, int col);

    /* Cursor movement, each returning the new cursor offset. Left and Right cross line ends; Up and
     * Down keep the cell column, clamped to the target line's end. */
    size_t wt_doc_left(wt_doc *d);
    size_t wt_doc_right(wt_doc *d);
    size_t wt_doc_up(wt_doc *d);
    size_t wt_doc_down(wt_doc *d);
    size_t wt_doc_line_start(wt_doc *d);
    size_t wt_doc_line_end(wt_doc *d);

    /** Places the cursor at a line and cell column, as a mouse click does. */
    void wt_doc_click(wt_doc *d, int line, int col);

    /** Inserts bytes at the cursor, which moves past them. Returns false when out of memory. */
    bool wt_doc_insert(wt_doc *d, const uint8_t *bytes, size_t n);

    /** Backspace: at a line's start, joins the line to the previous one, dropping the previous
     *  line's 0x14 paragraph-end symbol with the break; elsewhere deletes the previous cluster. */
    void wt_doc_backspace(wt_doc *d);

    /** Delete: at a line's end, joins the next line up by dropping the break; elsewhere deletes the
     *  cluster at the cursor. */
    void wt_doc_delete(wt_doc *d);

    /** Reformats the paragraph at the cursor to the wrap width, as the original's REFORM module
     *  does: its display lines are joined — each break restored to the space the wrap consumed — and
     *  re-split greedily at the last space before the width, the wrap point's space consumed by the
     *  break; a word longer than the width hard-breaks at the width. A break ending the span (the
     *  doc-end paragraph's terminator) is kept. The width is in the app's units (pixels with a
     *  per-character advance, cells without). The selection is cleared, its offsets shifted. Returns
     *  the new cursor offset. */
    size_t wt_doc_reformat(wt_doc *d, int wrap_width);

    /** Splits the cursor's display line when it overflows the wrap width, as typing at the margin
     *  does in the original: at the last space before the width, the space consumed by the break,
     *  or hard at the width when no space fits. Returns true when any split happened. */
    bool wt_doc_wrap_line(wt_doc *d, int wrap_width);

    /* ----- The text attributes. The state is the toggle bytes' running XOR, and it RESETS at each
     *  0x14 paragraph-end symbol while persisting across bare line breaks — the original's own
     *  tutorials leave headings' attributes unclosed at their paragraph ends and render sanely, which
     *  only the reset explains. */

    /** The attribute state governing the byte at off, as a WT_ATTR_* bitmask. */
    unsigned wt_attr_state_at(const wt_doc *d, size_t off);

    /* ----- The selection. Live, it is the range between the anchor and the cursor; fixed, it is
     *  sel_start..sel_end and no longer follows the cursor. */

    /** The selection's half-open range; false when there is none or it is empty. */
    bool wt_doc_selection(const wt_doc *d, size_t *start, size_t *end);

    /** F5: begin the selection at the cursor; it follows the cursor until fixed. */
    void wt_doc_sel_begin(wt_doc *d);

    /** Begin the selection at an explicit offset (a drag's start). */
    void wt_doc_sel_begin_at(wt_doc *d, size_t off);

    /** F6: fix the selection, including the character at the end cursor, as the original's does. */
    void wt_doc_sel_end(wt_doc *d);

    /** Fix the live range as it is (a drag's release, a shift+click). */
    void wt_doc_sel_fix(wt_doc *d);

    /** Select whole lines, from the first line's start to the last line's end (the far-left column). */
    void wt_doc_sel_lines(wt_doc *d, int first_line, int last_line);

    /** De-select (Escape, a plain click, typing). */
    void wt_doc_sel_clear(wt_doc *d);

    /** The Font menu's attribute commands: set the attribute on the selection, or remove it when the
     *  selection uniformly has it — the original's tutorial has choosing an active attribute remove
     *  it. The text outside the selection keeps its state. The selection survives, fixed. */
    void wt_doc_attr_toggle(wt_doc *d, unsigned bit);

    /** The Font menu's Normal command: strip every attribute from the selection. */
    void wt_doc_attr_normal(wt_doc *d);

#ifdef __cplusplus
}
#endif

#endif