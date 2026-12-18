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
 * @file dict.h
 * @brief The input methods' dictionaries: readings and the characters or words they are written with.
 *
 * The input methods' dictionaries (decision D060): \DOS64\FEPJA.DIC, FEPKO.DIC and FEPZH.DIC, which
 * tools/nls/gen_ime.py makes at build time from SKK-JISYO and Unihan. Each maps readings to the characters or words
 * they are written with, most used first. Every number is little-endian.
 *
 * - A 24-byte header: the magic "DOS64FEP", the format version (uint16_t), the language (IME_DICT_*, uint16_t), the
 *   number of readings (uint32_t), the offset of their index (uint32_t) and the size of the file (uint32_t).
 * - The index: the offset of each entry (uint32_t), in the order of their readings' bytes.
 * - The entries: the reading in UTF-8 and a NUL, then each candidate in UTF-8 and a NUL, and an empty string after the
 *   last. The file ends with two NULs.
 *
 * Japanese readings are hiragana, those of words with okurigana (SKK's okuri-ari entries) the stem and the first
 * letter of the okurigana's romaji, such as "かk" for 書く. Korean readings are Hangul syllables and their candidates
 * hanja. Chinese readings are toneless pinyin in ASCII, with v for ü, and each candidate starts with its tone, a digit
 * from 1 to 5 (5 for the neutral tone).
 */

#ifndef DOS64_IME_DICT_H
#define DOS64_IME_DICT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define IME_DICT_MAGIC       "DOS64FEP"
#define IME_DICT_VERSION     1
#define IME_DICT_HEADER_SIZE 24

#define IME_DICT_JAPANESE 1
#define IME_DICT_KOREAN   2
#define IME_DICT_CHINESE  3

    /** A dictionary in memory. */
    typedef struct
    {
        const uint8_t *data;
        size_t         size;
        uint32_t       count;  ///< Readings.
        uint32_t       index;  ///< Offset of the index.
        uint16_t       language;
    } ime_dict;

    /** Checks a dictionary file in memory and fills @p dict; false when it is not one or is damaged. */
    bool ime_dict_open(ime_dict *dict, const void *data, size_t size);

    /**
     * The first candidate of the reading of @p length bytes at @p reading, or NULL when the dictionary does not have
     * it. ime_dict_next gives the others.
     */
    const char *ime_dict_find(const ime_dict *dict, const char *reading, size_t length);

    /** The candidate after @p candidate, or NULL after the last. */
    const char *ime_dict_next(const char *candidate);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_IME_DICT_H