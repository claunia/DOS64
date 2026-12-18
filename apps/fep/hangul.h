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
 * @file hangul.h
 * @brief Hangul syllables composed on the two-set keyboard.
 *
 * Typing Korean: Hangul syllables composed from the jamo of the standard two-set keyboard (Dubeolsik, KS X 5002), as
 * Korean input methods compose them: an initial consonant, a vowel and a final consonant, vowels and finals that
 * combine (ㅗ and ㅏ make ㅘ, ㄹ and ㄱ make ㄺ), and a final that moves to the next syllable when a vowel follows it.
 */

#ifndef DOS64_IME_HANGUL_H
#define DOS64_IME_HANGUL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define IME_HANGUL_HISTORY 8

    /** A syllable being composed: compatibility jamo (U+3131-U+3163), or 0 for none. */
    typedef struct
    {
        uint16_t initial;
        uint16_t vowel;
        uint16_t final;
    } ime_hangul_parts;

    typedef struct
    {
        ime_hangul_parts now;
        ime_hangul_parts history[IME_HANGUL_HISTORY];  ///< The syllable before each jamo, for Backspace.
        uint8_t          depth;
    } ime_hangul;

    /** The jamo of a key on the two-set keyboard, the shifted ones for capitals; 0 for keys without one. */
    uint32_t ime_hangul_jamo(char key);

    /** Empties the syllable being composed. */
    void ime_hangul_reset(ime_hangul *hangul);

    /** Adds a jamo: returns the syllable it finished, which goes to the program, or 0. */
    uint32_t ime_hangul_add(ime_hangul *hangul, uint32_t jamo);

    /** Takes back the last jamo; false when there was none. */
    bool ime_hangul_backspace(ime_hangul *hangul);

    /** The syllable or lone jamo being composed, or 0. */
    uint32_t ime_hangul_current(const ime_hangul *hangul);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_IME_HANGUL_H