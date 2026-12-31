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
 * @brief WRITE.APP's document model: the .SWD format natively in memory (D494).
 *
 * The document is Sapphire Write's own format held directly in memory, not GEM Write's .DOC bytes
 * with a converter around them: one buffer of NUL-separated paragraph payloads, each payload
 * byte-identical to its .SWD TEXT entry — UTF-8 text with inline markers — so saving serializes
 * the model as it is and loading reads it in as it is. GEM Write's .DOC/.FMT files are import
 * only, converted into this model at Open (import.c).
 *
 * A payload's bytes below 0x20 are always markers, never text (UTF-8 text never contains them):
 * 01 <b> sets an attribute explicitly (bit7 on/off, bits 0-6 the attribute: 1 bold, 2 italic,
 * 3 underline) instead of GEM Write's invisible toggle bytes, 04 <n> the em size in pixels
 * (255: the document's default, so no marker contains the zero byte that separates paragraphs),
 * 05 <n> <name> the typeface's file name (255: the document's default), 09 is a tab character,
 * 02 an embedded command and 03 <id> a picture anchor (both defined, written by their own increments).
 * A marker never contains a zero byte — the paragraph separator — so the anchor's id is a single
 * byte, 1 to 255 (D514). The
 * attribute state governing a character is the paragraph's markers applied from its start — the
 * state starts at zero at each paragraph, as the toggle semantics reset at the paragraph end —
 * and explicit set/clear markers make applying an attribute idempotent under editing.
 *
 * Paragraphs are logical, never pre-wrapped: the display lines are computed by the layout at the
 * current width (wt_doc_layout), wrapping at the last space before it with the space consumed by
 * the break, as the original's REFORM module does, and re-wrapping live at any font, size or
 * margin — the point of the format. The document's bytes never change on a wrap.
 *
 * The pagination (D505) is a second cache over the layout, computed by wt_doc_paginate from the
 * page format's numbers: each display line's page and line within it, its glyph row's y offset,
 * and the page break rules — with the original's command lines (".." in columns 1 and 2)
 * displayed as the text they are but not counted in the page length, and "..page" forcing the
 * next line onto a new page.
 *
 * The cursor rests at cluster boundaries — a cluster is a marker run plus its UTF-8 character —
 * and at paragraph boundaries (the NUL separators), so it never lands inside a marker or a
 * UTF-8 sequence.
 *
 * The display width is measured per UTF-8 character through the advance callback (pixels with the
 * proportional font, cells without); in symbols mode (Ctrl+F3) every byte is one grid cell and
 * the markers show as glyphs.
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

    /** A display line, computed by the layout: its byte range within its paragraph's payload
     *  (markers included), and its vertical metrics — the maxima over its characters' em sizes,
     *  so a mixed-size line grows to its tallest span and every span sits on the shared baseline. */
    typedef struct
    {
        size_t start, end;
        bool   pic_cont; /* a picture anchor's continuation line (D514): the picture is drawn from
                            the group's first line, so a damage anywhere in the group repaints it */
        int    height;     /* the line's height in pixels */
        int    baseline;   /* the baseline's offset from the line's top */
        int    ink_bottom; /* the lowest glyph ink's offset from the line's top, for the page rule */
    } wt_line;

    /** The vertical metrics of an em size in pixels, queried by the layout for each display
     *  line's spans: the line height, the baseline's offset from the text's top (where a capital
     *  sits) and the glyphs' ink bottom (where a descender ends). */
    typedef struct
    {
        int line_h, ascent, ink_bottom;
    } wt_metrics;

    /** A picture embedded in the document (D514): the anchor marker 03 <id> in a TEXT payload
     *  references one of these by its id. The pixels are 1-bit, row by row, ceil(width/8) bytes a
     *  row, a set bit ink — GEM Write's own world is monochrome and Sapphire's bitmap drawing is
     *  1-bit, so colour sources are flattened to ink and paper at import (D515). */
    typedef struct
    {
        uint16_t id;
        int      w, h;
        char     name[64];    /* the source file's name, for the graphics-off note */
        char     source[128]; /* the full source path, as the original's ..GEM line carries */
        uint8_t *rows;        /* ceil(w/8) * h bytes, malloc'd */
    } wt_picture;

    typedef struct
    {
        uint8_t *buf;     /* the paragraph payloads, NUL-separated */
        size_t   len;
        size_t   cap;
        unsigned long edit_gen; /* incremented when the bytes change, even at the same length */
        size_t   cursor;  /* byte offset, always at a cluster or paragraph boundary */
        char     path[128]; /* the file it was loaded from; "" while untitled */
        int      top;     /* the first visible display line */
        bool     symbols; /* Ctrl+F3: every byte is a grid cell and the markers show as glyphs */
        size_t   sel_anchor; /* WT_SEL_NONE when there is no selection */
        bool     sel_fixed;  /* the selection no longer follows the cursor */
        size_t   sel_start, sel_end; /* the fixed selection's range */
        /** The layout cache, computed by wt_doc_layout at the given width. */
        wt_line *lines;
        int      line_count, lines_cap;
        int      layout_width;
        bool     layout_dirty;
        /** The pagination cache (D505), computed by wt_doc_paginate: one allocation holding, per
         *  display line, its glyph row's y offset within the text (pg_y, with one extra entry for
         *  the text's end), its own slot's height (pg_h), its page (pg_page) and 1-based line
         *  within the page (pg_line), and whether a page break rule is drawn above it (pg_break);
         *  pg_slot is a default-size line's slot. NULL when never computed or out of memory. */
        void *pg_block;
        int  *pg_y, *pg_h, *pg_page, *pg_line;
        bool *pg_break;
        int   pg_cap, pg_slot;
        /** The embedded pictures (D514), referenced by the TEXT payloads' 03 <id> anchors. */
        wt_picture *pics;
        int         pic_count, pics_cap;
        unsigned    pics_gen;    /* bumped on any picture-store change, so the app's upload cache follows */
        int         line_h;      /* the display line's height in pixels, set by the app before layout */
        int         layout_line_h; /* the line height the layout cache was computed at */
        bool        layout_symbols; /* the symbols mode the layout cache was computed in */
        /** A UTF-8 character's display width in the app's units (pixels with a per-character
         *  measurement, cells without), at the em size @p size in pixels governing the character
         *  (0: the document's default). In symbols mode it is called per byte, with len 1 and
         *  size 0. NULL: one unit a character, none a marker. */
        int    (*advance)(const uint8_t *utf8, size_t len, unsigned size, void *ctx);
        void    *advance_ctx;
        /** The vertical metrics of an em size, for the layout's per-line heights and baselines
         *  (0: the document's default). NULL: the uniform d->line_h, the baseline at its bottom. */
        wt_metrics (*size_metrics)(unsigned size, void *ctx);
        void       *size_metrics_ctx;
        /** Style-aware forms of the callbacks above. font is the marker's file name and font_len
         *  its length; NULL and 0 mean the document's default typeface. When set, the layout uses
         *  these in preference to the size-only callbacks, so older callers keep working. */
        int    (*advance_style)(const uint8_t *utf8, size_t len, unsigned size, const char *font,
                                size_t font_len, void *ctx);
        void    *advance_style_ctx;
        wt_metrics (*style_metrics)(unsigned size, const char *font, size_t font_len, void *ctx);
        void       *style_metrics_ctx;
    } wt_doc;

    #define WT_SEL_NONE ((size_t)-1)

    /* The attribute bits, as the markers' meaning: 1 bold, 2 italic, 3 underline. */
    #define WT_ATTR_BOLD      0x01u
    #define WT_ATTR_ITALIC    0x02u
    #define WT_ATTR_UNDERLINE 0x04u
    #define WT_ATTR_ALL       0x07u

    /* The marker bytes. */
    #define WT_MARK_ATTR   0x01u /* 01 <b>: an explicit attribute state */
    #define WT_MARK_COMMAND 0x02u /* 02 <b> [z]: an embedded command */
    #define WT_MARK_PICTURE 0x03u /* 03 <id u16>: a picture anchor */
    #define WT_MARK_SIZE   0x04u /* 04 <n>: the em size in pixels, WT_SIZE_DEFAULT: the default */
    #define WT_MARK_FONT   0x05u /* 05 <n> <name>: the typeface, WT_FONT_DEFAULT: the default */
    #define WT_MARK_TAB    0x09u /* a tab character */

    /** The size marker's parameter for the document's default: 255, so that no marker contains
     *  the zero byte that separates paragraphs (a 04 00 pair would read as a paragraph end). */
    #define WT_SIZE_DEFAULT 0xFFu

    /** The typeface marker's default sentinel and longest file name. A named marker is
     *  05 <length> <bytes>, the name printable ASCII; the default is the two bytes 05 FF. */
    #define WT_FONT_DEFAULT  0xFFu
    #define WT_FONT_NAME_MAX 254u

    void wt_doc_init(wt_doc *d);
    void wt_doc_free(wt_doc *d);

    /** Replaces the document with a byte stream built in memory, taking ownership of @p data — the
     *  importer's and the .SWD reader's output. Marks the layout dirty. */
    void wt_doc_set_bytes(wt_doc *d, uint8_t *data, size_t len, const char *path);

    /** Empties the document, as File > New does. */
    void wt_doc_clear(wt_doc *d);

    /* ----- The layout: the display lines at the current width. */

    /** Computes the display lines at @p width when the document changed or the width did. Must be
     *  called before the line functions after any edit. */
    void wt_doc_layout(wt_doc *d, int width);

    /** The number of display lines; the trailing remainder always counts, even empty. */
    int wt_doc_line_count(const wt_doc *d);

    /** The idx-th display line, 0-based. Returns false when idx is past the last. */
    bool wt_doc_line_at(const wt_doc *d, int idx, wt_line *out);

    /** The display line holding the byte offset off, and its 0-based index. An offset at a hard
     *  break belongs to the line starting there; an offset on a consumed wrap space or a paragraph
     *  end belongs to the line ending there. */
    int wt_doc_line_of(const wt_doc *d, size_t off, wt_line *out);

    /** The display width of the line's bytes before a byte offset, in the app's units: the sum of
     *  the characters' advances, the markers none. */
    int wt_doc_col_of(const wt_doc *d, const wt_line *ln, size_t off);

    /** The byte offset of a line's display width position — the cluster whose cell contains it —
     *  clamped to the line's end. */
    size_t wt_doc_offset_of(const wt_doc *d, const wt_line *ln, int col);

    /** Searches the document's bytes for a term, forward from off, wrapping at the end back to the
     *  start and stopping after the whole circle (D507): inclusive starts at off itself, exclusive
     *  at the next byte, so a match beginning exactly at the cursor is found by the Find dialog and
     *  skipped by Find Next, as the original behaves. The term is plain bytes — the dialog's field
     *  takes ASCII only, which is the UTF-8 the document holds for those characters — and a match
     *  never spans a paragraph's NUL separator. Returns true with the match's half-open byte range. */
    bool wt_doc_find(const wt_doc *d, const uint8_t *term, size_t term_len, size_t off, bool inclusive,
                     size_t *start, size_t *end);

    /** Rebuilds the pagination cache (D505) from the layout and the page format's numbers.
     *  @p spacing multiplies each display line's own height into its slot — the line height times
     *  the line spacing — @p capacity the page's display lines (0: pagination off, no pages and no
     *  rules) and @p leading the extra gap a page break opens above the new page's first line. A
     *  paragraph starting with ".." in columns 1 and 2 is a command line: displayed as the text it
     *  is, but not counted in the page length; "..page" forces the next line onto a new page.
     *  Returns false when out of memory, keeping the previous cache. */
    bool wt_doc_paginate(wt_doc *d, int spacing, int capacity, int leading);

    /* ----- The embedded pictures (D514). ----- */

    /** Adds a picture with the given id (1 to 255: the anchor marker's single byte can hold no
     *  zero, the paragraph separator), copying its 1-bit rows (ceil(w/8) * h bytes). Returns 0
     *  on success, -1 on error (bad dimensions, no rows, the id already taken, out of memory).
     *  Marks the layout dirty: an anchor that referenced the id unknown gains its lines. */
    int wt_doc_picture_add(wt_doc *d, uint16_t id, int w, int h, const char *name, const char *source,
                           const uint8_t *rows);

    /** The next free picture id, for Insert Graphics: the lowest no picture has, or 256 when none is free. */
    uint16_t wt_doc_picture_next_id(const wt_doc *d);

    /** Whether an anchor in the text references the picture @p id. */
    bool wt_doc_picture_used(const wt_doc *d, uint16_t id);

    /** Drops the pictures no anchor in the text references any more, as deleted ones. */
    void wt_doc_pictures_prune(wt_doc *d);

    /** The picture an anchor's id references, or NULL. */
    const wt_picture *wt_doc_picture_find(const wt_doc *d, uint16_t id);

    /** The display lines a picture's anchor occupies: ceil(h / line_h), at least one, one for an
     *  unknown id. */
    int wt_doc_picture_lines(const wt_doc *d, uint16_t id);

    /** The first display line of the picture-anchor group line idx belongs to, or -1 when idx is
     *  not a picture line (or symbols mode shows the markers as cells instead). */
    int wt_doc_anchor_line(const wt_doc *d, int idx);

    /** Insert Graphics... (D515): the anchor marker for @p id spliced at the cursor as its own
     *  paragraph — before the cursor's paragraph at its start, after it at its end, between the
     *  split head and tail mid-paragraph, verbatim into an empty document. Marks the layout dirty.
     *  Returns false when out of memory. */
    bool wt_doc_insert_picture(wt_doc *d, uint16_t id);

    /* Cursor movement, each returning the new cursor offset. Left and Right cross paragraph ends;
     * Up and Down keep the pixel column, clamped to the target line. */
    size_t wt_doc_left(wt_doc *d);
    size_t wt_doc_right(wt_doc *d);
    size_t wt_doc_up(wt_doc *d);
    size_t wt_doc_down(wt_doc *d);
    size_t wt_doc_line_start(wt_doc *d);
    size_t wt_doc_line_end(wt_doc *d);

    /** Places the cursor at a line and pixel column, as a mouse click does. */
    void wt_doc_click(wt_doc *d, int line, int col);

    /** Inserts bytes at the cursor, which moves past them — UTF-8 text, marker bytes, or a single
     *  NUL to split a paragraph (Enter). Marks the layout dirty. Returns false when out of memory. */
    bool wt_doc_insert(wt_doc *d, const uint8_t *bytes, size_t n);

    /** Insert Text... (File menu, Alt+F2): another document's buffer spliced at the cursor
     *  (D513). The inserted bytes are whole paragraphs: at a paragraph's end they follow it
     *  whole, elsewhere they go at the cursor with a paragraph break after them, so the split
     *  paragraph's tail starts its own paragraph after the inserted whole — the original splices
     *  the file's bytes at the cursor and its files end with their last paragraph's mark
     *  (verified: the tutorial .DOCs end 14h 0Dh 0Ah), which this model maps to the break after
     *  the inserted bytes; mid-paragraph the head joins the inserted first paragraph, as the
     *  original's byte splice does. An empty document inserts nothing, into an empty document
     *  the bytes go verbatim. The cursor is left past the inserted bytes. Marks the layout
     *  dirty. Returns false when out of memory. */
    bool wt_doc_insert_doc(wt_doc *d, const uint8_t *bytes, size_t n);

    /** Backspace: at a paragraph's start, joins it to the previous one dropping the NUL; elsewhere
     *  deletes the previous cluster (its markers and its character). */
    void wt_doc_backspace(wt_doc *d);

    /** Delete: at a paragraph's end, joins the next one up dropping the NUL; elsewhere deletes the
     *  cluster at the cursor. */
    void wt_doc_delete(wt_doc *d);

    /** Replaces the byte range start..end with the given bytes — a Replace Next or Replace All
     *  step (D508) — the cursor left past the replacement, as wt_doc_insert leaves it past
     *  inserted bytes. Marks the layout dirty. Returns false when out of memory. */
    bool wt_doc_replace(wt_doc *d, size_t start, size_t end, const uint8_t *bytes, size_t n);

    /* ----- The line commands (D510). ----- */

    /** Insert Line (Alt+F3): a blank line above the cursor's display line, as a new empty
     *  paragraph (this model has no hard display breaks — see ARCHITECTURE.md D510). The cursor
     *  moves onto the blank line. Marks the layout dirty. Returns false when out of memory. */
    bool wt_doc_insert_line(wt_doc *d);

    /** Center Line (Alt+F9): the cursor's display line's leading spaces replaced by @p spaces,
     *  centering it between the margins with literal spaces as the original does. The cursor is
     *  left on the line's first text cluster. Marks the layout dirty. Returns false when out of
     *  memory. */
    bool wt_doc_center_line(wt_doc *d, size_t spaces);

    /** Delete Line (Ctrl+F4): the cursor's whole display line removed with its break — a
     *  mid-paragraph line with the wrap space after it, a paragraph-final line with the wrap
     *  space before it (the paragraph end stays), the only line with the whole paragraph. The
     *  cursor stays on the line number. Marks the layout dirty. */
    void wt_doc_delete_line(wt_doc *d);

    /** Delete word (F4): from the cursor through the end of the current word (the next one on a
     *  space) plus one trailing space, never crossing the paragraph's end. Marks the layout
     *  dirty. */
    void wt_doc_delete_word(wt_doc *d);

    /** Delete rest of line (Alt+F4): from the cursor through the end of the display line's
     *  content; at the line's start the whole line with its break, as Delete Line. Marks the
     *  layout dirty. */
    void wt_doc_delete_rest_of_line(wt_doc *d);

    /* ----- The text attributes. The state governing a character is its paragraph's explicit
     *  markers applied from the paragraph's start, where the state is zero. */

    /** The attribute state governing the byte at off, as a WT_ATTR_* bitmask: the markers before
     *  off applied from the paragraph's start. */
    unsigned wt_attr_state_at(const wt_doc *d, size_t off);

    /** The attribute bit of a marker's attribute number (1-3), 0 when unknown. */
    unsigned wt_attr_bit(unsigned attr_num);

    /** The marker's attribute number of an attribute bit. */
    unsigned wt_attr_num(unsigned bit);

    /** The em size in pixels governing the byte at off: the size markers before off applied from
     *  the paragraph's start, where the size is the document's default (returned as 0). */
    unsigned wt_size_at(const wt_doc *d, size_t off);

    /** The em size a size marker's parameter byte encodes: WT_SIZE_DEFAULT reads as 0, the
     *  document's default; any other byte is the em size itself. */
    unsigned wt_size_decode(uint8_t byte);

    /** Rewrites [start, end) so every character carries the em size @p size in pixels (0: the
     *  document's default), restoring the size governing the first character after it, as the
     *  attribute rewrite does for the attribute bits. The selection is left fixed over the
     *  formatted text, the cursor at its end. */
    void wt_doc_size_set(wt_doc *d, size_t start, size_t end, unsigned size);

    /** The typeface governing the byte at off. Returns the file name's length and sets @p name to
     *  its bytes inside the document buffer, or to NULL when the document's default governs. */
    size_t wt_font_at(const wt_doc *d, size_t off, const char **name);

    /** Rewrites [start, end) so every character uses the typeface file @p name of @p name_len
     *  bytes (NULL or 0: the document's default), restoring the typeface governing the first
     *  character after it. The selection is left fixed over the formatted text, the cursor at its
     *  end, as the size rewrite leaves them. */
    void wt_doc_font_set(wt_doc *d, size_t start, size_t end, const char *name, size_t name_len);

    /** The Font menu's Normal command: reset the selection's attributes, size and typeface to the
     *  document's defaults, preserving the styles outside it. */
    void wt_doc_style_normal(wt_doc *d);

    /** Inserts typed bytes at the cursor with the given character style. When the style differs
     *  from the text around the insertion, markers before the bytes select it and markers after
     *  them restore the following text's original style, so caret formatting never leaks into
     *  unselected text. The cursor stays after the inserted bytes and before the restore markers,
     *  where the requested style remains active for the next character. Returns false when out of
     *  memory or the style's file name is invalid. */
    bool wt_doc_insert_styled(wt_doc *d, const uint8_t *bytes, size_t n, unsigned attr, unsigned size,
                              const char *font, size_t font_len);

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

    /** Sets a fixed selection over start..end with the cursor at its start — a found match, as the
     *  original leaves it: the text selected, the cursor at its beginning (D507). The cursor is
     *  snapped to a cluster boundary, never inside a marker or a UTF-8 sequence. */
    void wt_doc_sel_set(wt_doc *d, size_t start, size_t end);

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

    /* ----- UTF-8 and the markers, shared by the drawing code, the importer and the .SWD file. */

    /** Decodes one UTF-8 code point, returning its byte length; invalid input decodes as '?' with
     *  length 1. */
    size_t wt_utf8_decode(const uint8_t *s, size_t n, uint32_t *cp);

    /** Encodes a code point as UTF-8, returning its byte length (1 to 3; above the BMP, '?'). */
    size_t wt_utf8_encode(uint32_t cp, char out[4]);

    /** The marker's byte length at p (p[0] below 0x20), bounded by n; 0 when p[0] is not a marker
     *  byte. Never 0 for a marker byte, so walking payloads cannot stall. */
    size_t wt_marker_len(const uint8_t *p, size_t n);

    /** Reads a typeface marker at p: returns the name's length and sets @p name to its bytes, or
     *  returns 0 with @p name NULL for the default or a truncated marker. */
    size_t wt_font_marker(const uint8_t *p, size_t n, const char **name);

    /* ----- CP437, GEM Write's character set, for the .DOC importer and the keyboard mapping. */

    /** Writes a CP437 byte as UTF-8, returning its length. */
    size_t wt_cp437_to_utf8(uint8_t b, char out[4]);

#ifdef __cplusplus
}
#endif

#endif