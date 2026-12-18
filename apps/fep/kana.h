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
 * @file kana.h
 * @brief Romaji, hiragana, katakana and half-width katakana.
 *
 * Typing Japanese: romaji turned into hiragana as Japanese input methods do (Hepburn and kunrei-shiki, a doubled
 * consonant for a small tsu, n before a consonant for ん, x or l before a vowel for small kana), and the conversions
 * between hiragana, katakana and the half-width katakana of code page 932.
 */

#ifndef DOS64_IME_KANA_H
#define DOS64_IME_KANA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define IME_ROMAJI_MAX 4  ///< Letters of the longest romaji, such as "xtsu".

    /**
     * Turns the romaji in @p pending (@p *length lowercase letters, apostrophes or hyphens) into hiragana: the kana
     * go to @p out (at most @p max) and the letters that may still become kana stay in @p pending. With @p final
     * the rest is turned too, a lone n into ん, and what is no kana stays as its ASCII letters. Returns the number
     * of characters put in @p out.
     */
    size_t ime_romaji(char *pending, size_t *length, bool final, uint32_t *out, size_t max);

    /** The katakana of a hiragana character; anything else as it is. */
    uint32_t ime_katakana(uint32_t character);

    /** The hiragana of a katakana character; anything else as it is. */
    uint32_t ime_hiragana(uint32_t character);

    /**
     * The half-width katakana of a hiragana or katakana character, with its voiced sound mark (ﾞ or ﾟ) after it:
     * returns 1 or 2 characters put in @p out, or 0 when it has none.
     */
    size_t ime_halfwidth(uint32_t character, uint32_t out[2]);

    /**
     * The hiragana of half-width katakana (U+FF61-U+FF9F) as typed with Kana Lock: ﾞ and ﾟ voice the hiragana
     * before them, given in @p previous, and then the result replaces it (@p *replace is set). Returns 0 for
     * anything else.
     */
    uint32_t ime_from_halfwidth(uint32_t character, uint32_t previous, bool *replace);

    /** The full-width form of a printable ASCII character, with Japanese punctuation for , . - [ ] / and ~. */
    uint32_t ime_fullwidth(char character);

    /**
     * The letter SKK-JISYO's okuri-ari readings give the first kana of an okurigana: its romaji's first letter, as k
     * for く, t for っ and n for ん; 0 for anything else.
     */
    char ime_okuri_letter(uint32_t hiragana);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_IME_KANA_H