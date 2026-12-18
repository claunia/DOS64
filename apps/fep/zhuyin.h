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
 * @file zhuyin.h
 * @brief Zhuyin on the Dai-Chien keyboard, and its pinyin.
 *
 * Typing Chinese with zhuyin (bopomofo) on the standard keyboard of Taiwan (the Dai-Chien layout): the symbol each key
 * gives, the tone keys, and the pinyin of a syllable, with which the dictionary is searched.
 */

#ifndef DOS64_IME_ZHUYIN_H
#define DOS64_IME_ZHUYIN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define IME_PINYIN_MAX 8  ///< Bytes of the longest pinyin syllable, such as "zhuang", and its NUL.

    /** Where a symbol goes in a syllable. */
    enum
    {
        IME_ZHUYIN_INITIAL,
        IME_ZHUYIN_MEDIAL,
        IME_ZHUYIN_FINAL,
        IME_ZHUYIN_PARTS
    };

    /** The bopomofo symbol of a key (U+3105-U+3129), and its part of a syllable; 0 for keys without one. */
    uint32_t ime_zhuyin_symbol(char key, int *part);

    /** The tone a key gives a syllable: Space 1, 6 2, 3 3, 4 4 and 7 the neutral tone, 5; 0 for other keys. */
    int ime_zhuyin_tone(char key);

    /** The mark of a tone (ˊ, ˇ, ˋ or ˙), or 0 for the first tone. */
    uint32_t ime_zhuyin_tone_mark(int tone);

    /**
     * The toneless pinyin of a syllable of zhuyin, its parts given as symbols or 0, in ASCII with v for ü, put in
     * @p out (IME_PINYIN_MAX bytes). Returns its length, or 0 when the symbols make no syllable.
     */
    size_t ime_zhuyin_pinyin(const uint32_t parts[IME_ZHUYIN_PARTS], char *out);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_IME_ZHUYIN_H