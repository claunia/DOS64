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
 * @file ime.h
 * @brief The input methods: Japanese, Korean and Chinese.
 *
 * DOS64's input methods, the front-end processors of DOS/V and the Korean and Chinese DOSes (decision D060): what each
 * key does while one is on, what it composes and the candidates it offers, apart from how the keys arrive and how
 * the composition is shown, which FEP.EXE does.
 *
 * - Japanese: romaji, or kana with Kana Lock, typed as hiragana (or katakana), converted to kanji with Space or the
 *   Henkan key from SKK-JISYO's readings, in segments that Left, Right and Shift with them move between and resize.
 * - Korean: Hangul syllables composed on the two-set keyboard; F9 offers the hanja of the syllable.
 * - Chinese: pinyin, a character at a time, or zhuyin on the Dai-Chien keyboard with its tones, from Unihan's
 *   readings, the most used characters first.
 *
 * Keys come as the BIOS's key words and shift state; what the method makes for the program is left in ime.commit,
 * before the key itself when the key passes.
 */

#ifndef DOS64_IME_IME_H
#define DOS64_IME_IME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <ime/dict.h>
#include <ime/hangul.h>
#include <ime/zhuyin.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define IME_TEXT_MAX     48    ///< Characters a composition holds.
#define IME_PENDING_MAX  24    ///< Letters of romaji or pinyin not turned into characters yet.
#define IME_SEGMENTS_MAX 24    ///< Segments of a Japanese conversion.
#define IME_LIST_MAX     128   ///< Candidates of a list.
#define IME_LIST_BYTES   4096  ///< Bytes of their text.
#define IME_PAGE         9     ///< Candidates shown at once, chosen with 1 to 9.
#define IME_COMMIT_MAX   128   ///< Characters given to the program at once.

/// The shift state of a key, as the BIOS keeps it.
#define IME_SHIFT 0x03
#define IME_CTRL  0x04
#define IME_ALT   0x08

    typedef enum
    {
        IME_NONE,
        IME_JAPANESE,  ///< Code page 932.
        IME_KOREAN,    ///< Code page 949.
        IME_PINYIN,    ///< Code page 936, or 950 when asked for.
        IME_ZHUYIN,    ///< Code page 950.
    } ime_method;

    typedef enum
    {
        IME_PASS,   ///< The program gets the key, after ime.commit.
        IME_TAKEN,  ///< The method took the key; the program gets ime.commit only.
    } ime_result;

    /// What a cell of the composition is.
    typedef enum
    {
        IME_CELL_INPUT,      ///< Typed, not converted.
        IME_CELL_CONVERTED,  ///< Converted.
        IME_CELL_FOCUS,      ///< The segment being converted.
    } ime_cell_kind;

    typedef struct
    {
        uint32_t      character;
        ime_cell_kind kind;
    } ime_cell;

    /** Candidates, in UTF-8. */
    typedef struct
    {
        uint16_t    count;
        uint16_t    used;  ///< Bytes of text.
        const char *items[IME_LIST_MAX];
        char        text[IME_LIST_BYTES];
    } ime_list;

    typedef struct
    {
        uint8_t  start;
        uint8_t  length;
        uint16_t choice;
    } ime_segment;

    /** Whether the code page can show a character: candidates it cannot are left out. */
    typedef bool (*ime_can_show)(void *context, uint32_t character);

    typedef struct
    {
        ime_method      method;
        bool            on;
        bool            katakana;  ///< Japanese: kana are typed as katakana.
        const ime_dict *dict;
        ime_can_show    can_show;
        void           *context;

        uint32_t   text[IME_TEXT_MAX];  ///< Japanese: the kana typed; Chinese: the characters chosen.
        uint8_t    length;
        char       pending[IME_PENDING_MAX + 1];  ///< Romaji or pinyin.
        uint8_t    pending_length;
        uint32_t   zhuyin[IME_ZHUYIN_PARTS];  ///< The zhuyin syllable being typed.
        uint8_t    tone;                      ///< Its tone, once given.
        ime_hangul hangul;

        bool        converting;  ///< Japanese: the kana are being converted, in segments.
        uint8_t     segment_count;
        uint8_t     focus;
        ime_segment segments[IME_SEGMENTS_MAX];
        int16_t     specials[3];  ///< The hiragana, katakana and half-width candidates of the focus, or -1.

        bool     listing;  ///< The candidate list is shown.
        uint16_t choice;   ///< The candidate chosen in it.
        uint8_t  span;     ///< Pinyin: the letters the candidates are for.
        ime_list list;     ///< The candidates of the focus, the syllable or the pinyin.
        ime_list scratch;

        uint32_t commit[IME_COMMIT_MAX];
        uint16_t commit_length;
    } ime;

    /** Starts a method, off, with its dictionary (NULL without one) and a check of the code page's characters. */
    void ime_init(ime *ime, ime_method method, const ime_dict *dict, ime_can_show can_show, void *context);

    /**
     * A key, as its BIOS key word and the shift state it was typed with: the keys that turn the method on and off
     * (Alt+` or the Kanji key in Japanese, Shift+Space in Korean, Ctrl+Space in Chinese) and, while it is on, the
     * keys it composes with. The characters for the program are left in ime->commit.
     */
    ime_result ime_key(ime *ime, uint16_t word, uint8_t shifts);

    /** Turns the method off, giving the program what was being composed. */
    void ime_off(ime *ime);

    /** Whether something is being composed. */
    bool ime_composing(const ime *ime);

    /**
     * The composition as it is shown: up to @p max cells, and in @p caret the cell the cursor is on. Returns the
     * number of cells.
     */
    size_t ime_composition(ime *ime, ime_cell *out, size_t max, size_t *caret);

    /** The candidates shown, and in @p chosen the one chosen; NULL when no list is shown. */
    const ime_list *ime_candidates(const ime *ime, uint16_t *chosen);

    /** What the status line shows for the method and its mode, in UTF-8, such as "あ" or "한". */
    const char *ime_mode(const ime *ime);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_IME_IME_H