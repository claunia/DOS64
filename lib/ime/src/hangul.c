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
 * @file hangul.c
 * @brief Hangul syllables composed on the two-set keyboard.
 */

#include <ime/hangul.h>

/// The jamo of the keys a to z, and of A to Z where Shift gives another.
static const uint16_t lower_jamo[] = u"ㅁㅠㅊㅇㄷㄹㅎㅗㅑㅓㅏㅣㅡㅜㅐㅔㅂㄱㄴㅅㅕㅍㅈㅌㅛㅋ";
static const uint16_t upper_jamo[] = u"ㅁㅠㅊㅇㄸㄹㅎㅗㅑㅓㅏㅣㅡㅜㅒㅖㅃㄲㄴㅆㅕㅍㅉㅌㅛㅋ";

/// The consonants in the order of initial consonants, and the order of finals, in compatibility jamo.
static const uint16_t initials[] = u"ㄱㄲㄴㄷㄸㄹㅁㅂㅃㅅㅆㅇㅈㅉㅊㅋㅌㅍㅎ";
static const uint16_t finals[]   = u" ㄱㄲㄳㄴㄵㄶㄷㄹㄺㄻㄼㄽㄾㄿㅀㅁㅂㅄㅅㅆㅇㅈㅊㅋㅌㅍㅎ";

/// Pairs that combine: the first, the second and what they make, finals then vowels.
static const uint16_t combined[][3] = {
    {u'ㄱ', u'ㅅ', u'ㄳ'},
    {u'ㄴ', u'ㅈ', u'ㄵ'},
    {u'ㄴ', u'ㅎ', u'ㄶ'},
    {u'ㄹ', u'ㄱ', u'ㄺ'},
    {u'ㄹ', u'ㅁ', u'ㄻ'},
    {u'ㄹ', u'ㅂ', u'ㄼ'},
    {u'ㄹ', u'ㅅ', u'ㄽ'},
    {u'ㄹ', u'ㅌ', u'ㄾ'},
    {u'ㄹ', u'ㅍ', u'ㄿ'},
    {u'ㄹ', u'ㅎ', u'ㅀ'},
    {u'ㅂ', u'ㅅ', u'ㅄ'},
    {u'ㅗ', u'ㅏ', u'ㅘ'},
    {u'ㅗ', u'ㅐ', u'ㅙ'},
    {u'ㅗ', u'ㅣ', u'ㅚ'},
    {u'ㅜ', u'ㅓ', u'ㅝ'},
    {u'ㅜ', u'ㅔ', u'ㅞ'},
    {u'ㅜ', u'ㅣ', u'ㅟ'},
    {u'ㅡ', u'ㅣ', u'ㅢ'},
};

#define FIRST_VOWEL    0x314F
#define LAST_VOWEL     0x3163
#define SYLLABLE_FIRST 0xAC00

static bool is_vowel(uint32_t jamo) { return jamo >= FIRST_VOWEL && jamo <= LAST_VOWEL; }

static int index_of(const uint16_t *table, uint32_t jamo)
{
    for(int i = 0; table[i]; i++)
        if(table[i] == jamo) return i;

    return -1;
}

static uint16_t combine(uint32_t first, uint32_t second)
{
    for(size_t i = 0; i < sizeof(combined) / sizeof(combined[0]); i++)
        if(combined[i][0] == first && combined[i][1] == second) return combined[i][2];

    return 0;
}

/** Splits a combined jamo into its two; false when it is not one. */
static bool split(uint32_t jamo, uint16_t *first, uint16_t *second)
{
    for(size_t i = 0; i < sizeof(combined) / sizeof(combined[0]); i++)
        if(combined[i][2] == jamo)
        {
            *first  = combined[i][0];
            *second = combined[i][1];
            return true;
        }

    return false;
}

uint32_t ime_hangul_jamo(char key)
{
    if(key >= 'a' && key <= 'z') return lower_jamo[key - 'a'];

    if(key >= 'A' && key <= 'Z') return upper_jamo[key - 'A'];

    return 0;
}

void ime_hangul_reset(ime_hangul *hangul)
{
    hangul->now   = (ime_hangul_parts){0, 0, 0};
    hangul->depth = 0;
}

static uint32_t compose(const ime_hangul_parts *parts)
{
    if(parts->initial && parts->vowel)
    {
        int initial = index_of(initials, parts->initial), final = parts->final ? index_of(finals, parts->final) : 0;

        return SYLLABLE_FIRST + ((uint32_t)initial * 21 + (parts->vowel - FIRST_VOWEL)) * 28 + (uint32_t) final;
    }

    return parts->initial ? parts->initial : parts->vowel;
}

uint32_t ime_hangul_current(const ime_hangul *hangul) { return compose(&hangul->now); }

/** Finishes the syllable and starts another with @p parts. */
static uint32_t finish(ime_hangul *hangul, ime_hangul_parts parts)
{
    uint32_t done = compose(&hangul->now);

    hangul->now   = parts;
    hangul->depth = 0;

    return done;
}

uint32_t ime_hangul_add(ime_hangul *hangul, uint32_t jamo)
{
    ime_hangul_parts *now = &hangul->now;
    ime_hangul_parts  was = *now;

    if(!jamo) return 0;

    if(hangul->depth < IME_HANGUL_HISTORY)
        hangul->history[hangul->depth] = was;
    else
    {
        for(int i = 1; i < IME_HANGUL_HISTORY; i++) hangul->history[i - 1] = hangul->history[i];

        hangul->history[IME_HANGUL_HISTORY - 1] = was;
    }

    uint8_t depth = hangul->depth < IME_HANGUL_HISTORY ? hangul->depth + 1 : IME_HANGUL_HISTORY;

    if(is_vowel(jamo))
    {
        // A final before a vowel starts the next syllable, or the second half of a combined one does.
        if(now->final)
        {
            uint16_t first, second, moved = now->final;

            now->final = 0;

            if(split(moved, &first, &second))
            {
                now->final = first;
                moved      = second;
            }

            uint32_t done = finish(hangul, (ime_hangul_parts){moved, (uint16_t)jamo, 0});

            hangul->history[0] = (ime_hangul_parts){moved, 0, 0};
            hangul->depth      = 1;

            return done;
        }

        if(now->vowel)
        {
            uint16_t both = combine(now->vowel, jamo);

            if(both)
            {
                now->vowel    = both;
                hangul->depth = depth;
                return 0;
            }

            return finish(hangul, (ime_hangul_parts){0, (uint16_t)jamo, 0});
        }

        now->vowel    = (uint16_t)jamo;
        hangul->depth = depth;
        return 0;
    }

    // A consonant: the initial, the final, the second half of a final, or the next syllable's initial.
    if(!now->initial && !now->vowel)
    {
        now->initial  = (uint16_t)jamo;
        hangul->depth = depth;
        return 0;
    }

    if(now->initial && now->vowel && !now->final && index_of(finals, jamo) > 0)
    {
        now->final    = (uint16_t)jamo;
        hangul->depth = depth;
        return 0;
    }

    if(now->final)
    {
        uint16_t both = combine(now->final, jamo);

        if(both)
        {
            now->final    = both;
            hangul->depth = depth;
            return 0;
        }
    }

    return finish(hangul, (ime_hangul_parts){(uint16_t)jamo, 0, 0});
}

bool ime_hangul_backspace(ime_hangul *hangul)
{
    if(!compose(&hangul->now)) return false;

    if(hangul->depth)
        hangul->now = hangul->history[--hangul->depth];
    else
        hangul->now = (ime_hangul_parts){0, 0, 0};

    return true;
}