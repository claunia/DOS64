// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file macencoding.h
 * @brief The Macintosh encodings of classic Mac OS, as AFP 2's servers spell names in them, and the one nearest each
 * DOS code page.
 *
 * Mac Japanese, Chinese and Korean have characters of two bytes, which are kept as their differences from the DOS
 * code page nearest each (932, 950, 949 and 936): they need that code page's pairs, which the system has whenever it
 * is the active code page. Text converts back to the bytes it came from: bytes that Apple maps to a character another
 * byte has too, or to a sequence of characters, are undefined.
 */

#ifndef DOS64_NLS_MACENCODING_H
#define DOS64_NLS_MACENCODING_H

#include <nls/codepage.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** A Macintosh encoding. */
    typedef struct
    {
        uint16_t        number;  ///< Mac OS's text encoding number: 0 Mac Roman, 1 Mac Japanese, 29 Central European...
        const char     *name;
        const uint16_t *single;      ///< Unicode of each byte, U+FFFD for undefined ones and for lead bytes.
        uint16_t        codepage;    ///< The DOS code page whose pairs it shares; 0 for single-byte encodings.
        const uint8_t  *lead_bytes;  ///< Ranges of lead bytes, first and last, then 0, 0.
        uint8_t         trail_first, trail_last;
        const uint16_t *overrides;  ///< Pairs whose character is not the code page's: the code and the character.
        uint16_t        override_count;
        const uint16_t *by_unicode;  ///< Indexes of @c overrides, by their characters.
        const uint16_t *absent;      ///< Ranges of the code page's pairs it lacks, first and last.
        uint16_t        absent_count;
    } nls_mac_encoding;

    extern const nls_mac_encoding nls_mac_encodings[];
    extern const unsigned         nls_mac_encoding_count;

    /** Finds an encoding by its number, or NULL. */
    const nls_mac_encoding *nls_mac_encoding_find(uint16_t number);

    /** The Macintosh encoding nearest a DOS code page: Mac Roman for every code page without another. */
    const nls_mac_encoding *nls_mac_encoding_for_codepage(uint16_t codepage);

    /**
     * Decodes one character of text in a Macintosh encoding: a byte, or a lead byte and its trail byte, whose
     * characters come from @p dbcs, the pairs of the encoding's code page, or the pairs registered for it when NULL.
     * @return Bytes used, 1 or 2, or 0 when @p length is 0; an undefined character is U+FFFD.
     */
    size_t nls_mac_decode(const nls_mac_encoding *encoding, const nls_dbcs *dbcs, const char *text, size_t length,
                          uint32_t *character);

    /** Encodes a character in a Macintosh encoding into @p out (2 bytes). @return Bytes written, or 0 when it lacks it.
     */
    size_t nls_mac_encode(const nls_mac_encoding *encoding, const nls_dbcs *dbcs, uint32_t character, char *out);

    /**
     * Converts @p length bytes of text in a Macintosh encoding to a terminated UTF-8 string.
     * @return The UTF-8 length, or (size_t)-1 when the text holds an undefined character or does not fit.
     */
    size_t nls_mac_to_utf8(const nls_mac_encoding *encoding, const nls_dbcs *dbcs, const char *text, size_t length,
                           char *out, size_t size);

    /**
     * Converts @p length bytes of UTF-8 to a terminated string in a Macintosh encoding.
     * @return Its length, or (size_t)-1 when the text is malformed, holds a character the encoding lacks, or does not
     *         fit.
     */
    size_t nls_mac_from_utf8(const nls_mac_encoding *encoding, const nls_dbcs *dbcs, const char *text, size_t length,
                             char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NLS_MACENCODING_H