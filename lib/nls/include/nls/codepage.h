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
 * @file codepage.h
 * @brief Code pages, Unicode, UTF-8 and UTF-16.
 *
 * DOS keeps short names and text in an 8-bit code page; long names and the native API use Unicode, as UTF-16 on disk
 * and UTF-8 in DOS64's interfaces. These functions convert between them and fold case for case-insensitive names.
 */

#ifndef DOS64_NLS_CODEPAGE_H
#define DOS64_NLS_CODEPAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// Stands for characters that cannot be shown in the target encoding.
#define NLS_REPLACEMENT_BYTE      '_'
#define NLS_REPLACEMENT_CHARACTER 0xFFFD

    /** A DOS code page: bytes 0x00-0x7F are ASCII, the tables give 0x80-0xFF. */
    typedef struct
    {
        uint16_t        number;
        const uint16_t *to_unicode;  ///< Unicode of bytes 0x80 to 0xFF.
        const uint8_t  *upper;       ///< Upper case of bytes 0x80 to 0xFF, within the code page.
    } nls_codepage;

    extern const nls_codepage nls_codepages[];
    extern const unsigned     nls_codepage_count;

    /** Finds a code page by number, or NULL. */
    const nls_codepage *nls_codepage_find(uint16_t number);

    /** Unicode of a byte in a code page. */
    uint32_t nls_byte_to_unicode(const nls_codepage *codepage, uint8_t byte);

    /** Byte for a Unicode character in a code page. Returns false when the code page lacks it. */
    bool nls_unicode_to_byte(const nls_codepage *codepage, uint32_t character, uint8_t *byte);

    /** Upper case of a byte, within the code page, as DOS folds short names. */
    uint8_t nls_byte_upper(const nls_codepage *codepage, uint8_t byte);

    /**
     * Upper case of a Unicode character for comparing long names: Latin, Greek and Cyrillic letters are folded; other
     * characters are returned unchanged.
     */
    uint32_t nls_unicode_upper(uint32_t character);

    /**
     * Decodes one UTF-8 character from at most @p length bytes.
     * @return Bytes used, or 0 for a malformed sequence (overlong, surrogate, out of range or cut short).
     */
    size_t nls_utf8_decode(const char *text, size_t length, uint32_t *character);

    /** Encodes a character as UTF-8 into @p out (4 bytes). Returns the number of bytes, or 0 for invalid characters. */
    size_t nls_utf8_encode(uint32_t character, char *out);

    /**
     * Converts UTF-16 to a terminated UTF-8 string, stopping at a 0 unit or after @p units units. Unpaired surrogates
     * become U+FFFD.
     * @return The UTF-8 length; when it is @p size or more the output was truncated.
     */
    size_t nls_utf16_to_utf8(const uint16_t *in, size_t units, char *out, size_t size);

    /**
     * Converts a UTF-8 string to UTF-16, without a terminator.
     * @return Units written, or (size_t)-1 when the input is malformed or does not fit in @p max units.
     */
    size_t nls_utf8_to_utf16(const char *in, uint16_t *out, size_t max);

    /** Compares two UTF-8 strings ignoring case, as for long file names. Malformed bytes compare as themselves. */
    int nls_utf8_casecmp(const char *a, const char *b);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NLS_CODEPAGE_H