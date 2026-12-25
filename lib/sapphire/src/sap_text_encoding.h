/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
/*
 * Sapphire: the DOS64 graphical environment's text encodings (D269).
 *
 * Shared by the bitmap and the TrueType text paths, so a text measures and draws identically whichever
 * font kind it uses: code-page bytes convert through the attr's code page where a path needs Unicode,
 * and UTF-8 decodes to code points that a bitmap font maps back through the code page.
 */

#ifndef SAP_TEXT_ENCODING_H
#define SAP_TEXT_ENCODING_H

#include <stddef.h>
#include <stdint.h>

#include "sap_font.h"
#include "nls/codepage.h"

/** The attr's code page table (D269): its number, or 437 — the system's default — when it is 0 or
 *  unknown. May return NULL only if 437 itself is missing, which the callers guard against. */
static inline const nls_codepage *text_codepage(uint16_t codepage)
{
    const nls_codepage *cp = nls_codepage_find(codepage ? codepage : 437);

    if(!cp) cp = nls_codepage_find(437);

    return cp;
}

/** Decodes one UTF-8 codepoint from @p text, advancing @p consumed past it (D269).
 *  Returns the codepoint, or 0xFFFD on invalid UTF-8, which takes one byte. */
static inline uint32_t text_utf8_decode(const char *text, size_t length, size_t *consumed)
{
    const uint8_t *s = (const uint8_t *)text;

    if(length == 0) { *consumed = 0; return 0xFFFD; }

    if(s[0] < 0x80) { *consumed = 1; return s[0]; }

    if((s[0] & 0xE0) == 0xC0 && length >= 2 && (s[1] & 0xC0) == 0x80)
    {
        *consumed = 2;
        return ((uint32_t)(s[0] & 0x1F) << 6) | (uint32_t)(s[1] & 0x3F);
    }

    if((s[0] & 0xF0) == 0xE0 && length >= 3 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80)
    {
        *consumed = 3;
        return ((uint32_t)(s[0] & 0x0F) << 12) | ((uint32_t)(s[1] & 0x3F) << 6) | (uint32_t)(s[2] & 0x3F);
    }

    if((s[0] & 0xF8) == 0xF0 && length >= 4 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 &&
       (s[3] & 0xC0) == 0x80)
    {
        *consumed = 4;
        return ((uint32_t)(s[0] & 0x07) << 18) | ((uint32_t)(s[1] & 0x3F) << 12) |
               ((uint32_t)(s[2] & 0x3F) << 6) | (uint32_t)(s[3] & 0x3F);
    }

    *consumed = 1;
    return 0xFFFD;
}

/** The character at @p pos of @p text as a Unicode code point, and the bytes it takes in @p consumed
 *  (D269), for the TrueType path: code-page bytes convert through the attr's code page; otherwise the
 *  text is UTF-8, as the path has always drawn it. An undefined byte gives U+FFFD. */
static inline uint32_t text_next_codepoint(const char *text, size_t length, size_t pos, unsigned encoding,
                                           uint16_t codepage, size_t *consumed)
{
    if(encoding == SAP_TEXT_ENCODING_CODEPAGE)
    {
        const nls_codepage *cp = text_codepage(codepage);

        *consumed = 1;

        if(!cp) return (uint8_t)text[pos];

        return nls_byte_to_unicode(cp, (uint8_t)text[pos]);
    }

    return text_utf8_decode(text + pos, length - pos, consumed);
}

/** The character at @p pos of @p text as a bitmap font's glyph byte, and the bytes it takes in
 *  @p consumed (D269): code-page bytes are glyph bytes as they are; a UTF-8 character maps through the
 *  attr's code page, and one the code page lacks gives -1, which the callers skip as a proportional font
 *  skips a character outside its range. */
static inline int text_next_glyph_byte(const char *text, size_t length, size_t pos, unsigned encoding,
                                       uint16_t codepage, size_t *consumed)
{
    if(encoding == SAP_TEXT_ENCODING_UTF8)
    {
        uint32_t           character = text_utf8_decode(text + pos, length - pos, consumed);
        const nls_codepage *cp       = text_codepage(codepage);
        uint8_t            byte;

        if(!cp || !nls_unicode_to_byte(cp, character, &byte)) return -1;

        return byte;
    }

    *consumed = 1;

    return (uint8_t)text[pos];
}

#endif
