// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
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

/// The most characters a byte of a code page stands for: a letter and its combining marks (D059).
#define NLS_SEQUENCE_MAX      4
/// The most bytes of UTF-8 the characters of a byte take in NFC, as nls_codepage_to_utf8 gives them.
#define NLS_SEQUENCE_UTF8_MAX 6

    /**
     * A DOS code page: bytes 0x00-0x7F are ASCII, the tables give 0x80-0xFF. In a double-byte code page (932, 936, 949
     * and 950) a lead byte and the byte after it make one character; the tables give its single bytes, U+FFFD for the
     * lead bytes, and the pairs are in DOS64's DBCS.SYS (nls_dbcs).
     *
     * Some of FreeDOS's code pages have letters with marks that Unicode has no character for, such as 777's a with
     * ogonek and acute: those bytes stand for a letter and its combining marks (D059). @c to_unicode has U+FFFD for
     * them, and @c sequences lists them: the byte, the number of characters and the characters, in NFC and then, when
     * it differs, in NFD, ending with a 0 byte.
     */
    typedef struct
    {
        uint16_t        number;
        const uint16_t *to_unicode;  ///< Unicode of bytes 0x80 to 0xFF.
        const uint8_t  *upper;       ///< Upper case of bytes 0x80 to 0xFF, within the code page.
        const uint8_t  *lead_bytes;  ///< Ranges of lead bytes, first and last, then 0, 0; NULL in single-byte ones.
        const uint16_t *sequences;   ///< Bytes that stand for a letter and its marks; NULL when there are none.
    } nls_codepage;

    extern const nls_codepage nls_codepages[];
    extern const unsigned     nls_codepage_count;

    /** Finds a code page by number, or NULL. */
    const nls_codepage *nls_codepage_find(uint16_t number);

    /**
     * Unicode of a byte in a code page: U+FFFD for an undefined byte, and for one that stands for a letter and its
     * combining marks, which nls_byte_to_characters gives.
     */
    uint32_t nls_byte_to_unicode(const nls_codepage *codepage, uint8_t byte);

    /**
     * The characters a byte stands for: its character, or a letter and its combining marks, in NFC.
     * @return Characters put in @p out, from 1 to NLS_SEQUENCE_MAX; an undefined byte gives U+FFFD.
     */
    size_t nls_byte_to_characters(const nls_codepage *codepage, uint8_t byte, uint32_t out[NLS_SEQUENCE_MAX]);

    /** Byte for a Unicode character in a code page. Returns false when the code page lacks it. */
    bool nls_unicode_to_byte(const nls_codepage *codepage, uint32_t character, uint8_t *byte);

    /**
     * The byte for the characters at the start of @p characters: the longest letter with combining marks, in NFC or
     * NFD, that a byte stands for, or else the first character's byte.
     * @return Characters the byte stands for, or 0 when the code page has no byte for the first character.
     */
    size_t nls_characters_to_byte(const nls_codepage *codepage, const uint32_t *characters, size_t count,
                                  uint8_t *byte);

    /**
     * A byte of 00h-7Fh whose glyph FreeDOS's font of a code page has at another byte: the font of 60258 has Azeri's
     * dotted capital I on 49h and the I at F2h, while DOS64 keeps 49h ASCII and gives F2h the dotted capital I (D051).
     * The kernel swaps the two glyphs, and FreeDOS's layouts, made for the font's order, have their two bytes swapped
     * too (D059).
     * @return False when the code page's font has every ASCII glyph in its place.
     */
    bool nls_codepage_moved_ascii(uint16_t number, uint8_t *ascii, uint8_t *moved);

    /** Whether a character is a combining mark, which a byte may stand for with the letter before it. */
    bool nls_is_combining(uint32_t character);

    /** Upper case of a byte, within the code page, as DOS folds short names. */
    uint8_t nls_byte_upper(const nls_codepage *codepage, uint8_t byte);

    /**
     * Upper case of a Unicode character for comparing long names: Latin (with the African and IPA letters of
     * FreeDOS's code pages), Greek and Cyrillic letters are folded; other characters are returned unchanged.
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

    /** Whether a code page has characters of two bytes. */
    bool nls_codepage_is_dbcs(const nls_codepage *codepage);

    /** Whether a byte starts a character of two bytes in a code page; always false in single-byte code pages. */
    bool nls_is_lead_byte(const nls_codepage *codepage, uint8_t byte);

/// Bytes of the largest DBCS lead byte table nls_codepage_dbcs_table gives.
#define NLS_DBCS_TABLE_SIZE 16

    /**
     * The DBCS lead byte table of a code page, as INT 21h AX=6507h points to it: a length word, the ranges of lead
     * bytes, first and last, and 0, 0, which the length counts. A single-byte code page has only the 0, 0.
     * @return Bytes written, at most NLS_DBCS_TABLE_SIZE, or 0 when @p size is too small.
     */
    size_t nls_codepage_dbcs_table(const nls_codepage *codepage, uint8_t *out, size_t size);

#define NLS_DBCS_MAGIC   "DOS64DBC"
#define NLS_DBCS_VERSION 1

    /**
     * The characters of two bytes of a double-byte code page, from DOS64's DBCS.SYS. They are kept apart from
     * nls_codepage, in a file, because they are large: about 9,600 characters in code page 932 and 22,000 in 936. The
     * file, generated by tools/nls/gen_dbcs.py, is little-endian:
     *
     * - A 16-byte header: the magic "DOS64DBC", the format version (uint16_t), the number of code pages (uint16_t) and
     *   the size of the file (uint32_t).
     * - A 24-byte entry for each code page: its number (uint16_t); the first and last lead byte and the first and last
     *   trail byte its table covers (uint8_t each); 2 reserved bytes; the offset of the table to Unicode (uint32_t),
     * the offset of the table from Unicode (uint32_t) and its number of pairs (uint32_t); 4 reserved bytes.
     * - The tables, at offsets that are multiples of 4. The table to Unicode has a uint16_t for each lead and trail
     *   byte it covers, lead by lead, U+FFFD where the code page has no character; the table from Unicode has pairs of
     *   uint16_t, the character and its code (lead << 8 | trail), sorted by character.
     *
     * The structure points into the file, which must stay in memory and be aligned to 2 bytes.
     */
    typedef struct
    {
        uint16_t        codepage;
        uint8_t         lead_first, lead_last;
        uint8_t         trail_first, trail_last;
        const uint16_t *to_unicode;
        const uint16_t *from_unicode;
        uint32_t        from_count;
    } nls_dbcs;

    /** Finds a code page's characters of two bytes in a DBCS.SYS file in memory. False when the file lacks it. */
    bool nls_dbcs_find(const void *file, size_t size, uint16_t codepage, nls_dbcs *out);

    /** The Unicode character of a lead and a trail byte, or U+FFFD. */
    uint32_t nls_dbcs_to_unicode(const nls_dbcs *dbcs, uint8_t lead, uint8_t trail);

    /** The code (lead << 8 | trail) of a character of two bytes. False when the code page has no such pair. */
    bool nls_dbcs_from_unicode(const nls_dbcs *dbcs, uint32_t character, uint16_t *code);

    /**
     * Makes @p dbcs the pairs of its code page that the functions below use when they are given none, so that code
     * converting names and text in any code page (lib/fs) needs no pairs of its own. The structure must stay; NULL for
     * @p dbcs forgets those of @p codepage.
     */
    void nls_dbcs_register(uint16_t codepage, const nls_dbcs *dbcs);

    /**
     * The pairs registered for a code page, or NULL. Built with NLS_DBCS_SYSTEM, the pairs of a code page none were
     * registered for are nls_dbcs_system's.
     */
    const nls_dbcs *nls_dbcs_registered(uint16_t codepage);

    /**
     * The pairs of a code page as the system has them, for code that has a copy of this library of its own and no
     * DBCS.SYS: an installable file system's, which asks the kernel. Defined by the component built with
     * NLS_DBCS_SYSTEM; NULL when the system has none. The structure must stay.
     */
    const nls_dbcs *nls_dbcs_system(uint16_t codepage);

    /**
     * Decodes one character of text in a code page: a byte, or a lead byte and its trail byte. @p dbcs may be NULL,
     * when the registered pairs are used, or without them the pairs become U+FFFD; a lead byte at the end of the text,
     * or before a 0 byte, is U+FFFD on its own, as is a byte that stands for a letter and its marks
     * (nls_byte_to_characters).
     * @return Bytes used: 1 or 2, or 0 when @p length is 0.
     */
    size_t nls_codepage_decode(const nls_codepage *codepage, const nls_dbcs *dbcs, const char *text, size_t length,
                               uint32_t *character);

    /**
     * Encodes a character in a code page into @p out (2 bytes): a byte, or a lead and a trail byte when @p dbcs, or the
     * pairs registered when it is NULL, has it. @return Bytes written, 1 or 2, or 0 when the code page lacks the
     * character.
     */
    size_t nls_codepage_encode(const nls_codepage *codepage, const nls_dbcs *dbcs, uint32_t character, char *out);

    /**
     * Encodes the character at the start of UTF-8 text in a code page into @p out (2 bytes): as nls_codepage_encode
     * does, but a letter and the combining marks after it go into their byte when the code page has one (D059).
     * @return UTF-8 bytes used, or 0 when the text is malformed or the code page lacks the character; @p count gets
     *         the bytes written, 1 or 2.
     */
    size_t nls_codepage_encode_utf8(const nls_codepage *codepage, const nls_dbcs *dbcs, const char *text, size_t length,
                                    char *out, size_t *count);

    /**
     * Whether a code page spells every character of UTF-8 text, as nls_codepage_encode_utf8() encodes them: a name it
     * does not spell would be shown with `?` for what it lacks, and could not be typed back, so it is shown by its
     * 8.3 alias instead (D392). @p dbcs as nls_codepage_encode() takes it. Malformed text is not spelled.
     */
    bool nls_codepage_spells_utf8(const nls_codepage *codepage, const nls_dbcs *dbcs, const char *text, size_t length);

    /**
     * Converts @p count bytes of text in a code page, pairs included, to a terminated UTF-8 string, with the registered
     * pairs; a byte that stands for a letter and its marks gives all of them. A 0 byte ends the text.
     * @return The UTF-8 length; it stops before a character that does not fit.
     */
    size_t nls_codepage_to_utf8(const nls_codepage *codepage, const char *text, size_t count, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NLS_CODEPAGE_H