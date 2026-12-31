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
 * @file swd.h
 * @brief WRITE.APP's own document format, a single chunked .SWD file (D494), held natively in
 *  memory.
 *
 * The .SWD format IS the document model (doc.h): one buffer of NUL-separated paragraph payloads,
 * each byte-identical to its TEXT entry, so saving serializes the model as it is and loading
 * reads it in as it is — no conversion in either direction. GEM Write's .DOC/.FMT files are
 * import only, converted into the model at Open (import.c); GEM Write does not need to read our
 * documents.
 *
 * The file: an 8-byte header (magic "SWD\x1A", version u16, flags u16) and then chunks, each a
 * 4-byte ASCII tag, a u32 little-endian length and its payload; unknown tags are skipped, so
 * later versions extend without breaking older readers. The chunks: INFO (title, author, created
 * and modified as DOS datetimes, generator), PAGE (the Page Format dialog's fields), RULR (the
 * margins and the tab stops in 1/100-inch units, font-independent), FONT (the default font's name
 * and em size in pixels) and TEXT (the logical paragraphs, each a u16 length and its payload,
 * never pre-wrapped so the text re-wraps at any font, size or margin). Inside TEXT payloads the
 * text is UTF-8 with inline markers: 01 <b> sets an attribute explicitly (bit7 on/off, bits 0-6
 * the attribute: 1 bold, 2 italic, 3 underline), 04 <n> the em size in pixels (255: the
 * document's default, the FONT chunk's — never 0, so no marker contains the zero byte that
 * separates paragraphs), 05 <n> <name> a per-character typeface (255: the FONT chunk's default;
 * otherwise a printable-ASCII file name), 09 a tab character, 02 an embedded command and
 * 03 <id> a picture anchor (both defined, written by their own increments; the id is a single
 * byte, 1 to 255, so no marker contains the zero byte that separates paragraphs); the payload's
 * end is the paragraph end. Unmarked documents save as version 1, documents carrying typeface
 * markers as version 2; the reader accepts both.
 */

#ifndef WRITE_SWD_H
#define WRITE_SWD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "doc.h"
#include "fmt.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** The document's non-text state, as the .SWD file's chunks hold it. */
    typedef struct
    {
        wt_page_format page;         /* PAGE: the Page Format dialog's fields */
        int            left;         /* RULR: the left margin, in 1/100 inch (pixels at 100 DPI) */
        int            right;        /* RULR: the right margin; 0: follow the text area's width */
        int            tabs[WT_FMT_MAX_STOPS]; /* RULR: the tab stops, in 1/100 inch */
        int            tab_count;
        char           font_name[64]; /* FONT: the default font's file name */
        int            font_size;    /* FONT: the em size in pixels */
        uint32_t       created;      /* INFO: the DOS datetimes, filled by the caller */
        uint32_t       modified;
    } wt_swd_info;

    /** Saves the document as a .SWD file: the header and the INFO, PAGE, RULR, FONT and TEXT
     *  chunks, the TEXT payloads taken verbatim from the model. Returns false when the file
     *  cannot be written or a paragraph past 64KB does not fit its u16 length. */
    bool wt_swd_save(const char *path, const wt_doc *d, const wt_swd_info *info);

    /** Loads a .SWD file: the TEXT payloads joined into the model's buffer and the info chunks,
     *  with the WRITE.FMT template's defaults for what the file does not carry. Returns false
     *  when the file is not a .SWD the reader understands. */
    bool wt_swd_load(const char *path, wt_doc *d, wt_swd_info *info);

#ifdef __cplusplus
}
#endif

#endif