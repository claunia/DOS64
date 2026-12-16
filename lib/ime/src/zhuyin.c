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
 * @file zhuyin.c
 * @brief Zhuyin on the Dai-Chien keyboard, and its pinyin.
 */

#include <ime/zhuyin.h>

typedef struct
{
    char     key;
    uint16_t symbol;
} zhuyin_key;

/// The Dai-Chien layout: the initials, the medials and the finals.
static const zhuyin_key keys[] = {
    {'1', u'ㄅ'},
    {'q', u'ㄆ'},
    {'a', u'ㄇ'},
    {'z', u'ㄈ'},
    {'2', u'ㄉ'},
    {'w', u'ㄊ'},
    {'s', u'ㄋ'},
    {'x', u'ㄌ'},
    {'e', u'ㄍ'},
    {'d', u'ㄎ'},
    {'c', u'ㄏ'},
    {'r', u'ㄐ'},
    {'f', u'ㄑ'},
    {'v', u'ㄒ'},
    {'5', u'ㄓ'},
    {'t', u'ㄔ'},
    {'g', u'ㄕ'},
    {'b', u'ㄖ'},
    {'y', u'ㄗ'},
    {'h', u'ㄘ'},
    {'n', u'ㄙ'},
    {'u', u'ㄧ'},
    {'j', u'ㄨ'},
    {'m', u'ㄩ'},
    {'8', u'ㄚ'},
    {'i', u'ㄛ'},
    {'k', u'ㄜ'},
    {',', u'ㄝ'},
    {'9', u'ㄞ'},
    {'o', u'ㄟ'},
    {'l', u'ㄠ'},
    {'.', u'ㄡ'},
    {'0', u'ㄢ'},
    {'p', u'ㄣ'},
    {';', u'ㄤ'},
    {'/', u'ㄥ'},
    {'-', u'ㄦ'},
};

/// The pinyin of the initials ㄅ to ㄙ.
static const char *const initial_pinyin[] = {"b", "p", "m", "f",  "d",  "t",  "n", "l", "g", "k", "h",
                                             "j", "q", "x", "zh", "ch", "sh", "r", "z", "c", "s"};

/// The pinyin of the finals ㄚ to ㄦ alone, after ㄧ, after ㄨ and after ㄩ (NULL where there is none).
static const char *const final_pinyin[][4] = {
    {  "a",   "ia",   "ua",   NULL},
    {  "o",   "io",   "uo",   NULL},
    {  "e",   NULL,   NULL,   NULL},
    {  "e",   "ie",   NULL,   "ve"},
    { "ai",   NULL,  "uai",   NULL},
    { "ei",   NULL,   "ui",   NULL},
    { "ao",  "iao",   NULL,   NULL},
    { "ou",   "iu",   NULL,   NULL},
    { "an",  "ian",  "uan",  "van"},
    { "en",   "in",   "un",   "vn"},
    {"ang", "iang", "uang",   NULL},
    {"eng",  "ing",  "ong", "iong"},
    { "er",   NULL,   NULL,   NULL},
};

#define SYMBOL_FIRST 0x3105
#define FIRST_MEDIAL 0x3127
#define FIRST_FINAL  0x311A
#define LAST_INITIAL 0x3119
#define LAST_FINAL   0x3126

uint32_t ime_zhuyin_symbol(char key, int *part)
{
    for(size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
        if(keys[i].key == key)
        {
            uint32_t symbol = keys[i].symbol;

            *part = symbol <= LAST_INITIAL   ? IME_ZHUYIN_INITIAL
                    : symbol >= FIRST_MEDIAL ? IME_ZHUYIN_MEDIAL
                                             : IME_ZHUYIN_FINAL;
            return symbol;
        }

    return 0;
}

int ime_zhuyin_tone(char key)
{
    switch(key)
    {
        case ' ':
            return 1;
        case '6':
            return 2;
        case '3':
            return 3;
        case '4':
            return 4;
        case '7':
            return 5;
        default:
            return 0;
    }
}

uint32_t ime_zhuyin_tone_mark(int tone)
{
    static const uint16_t marks[] = {0, 0, 0x02CA, 0x02C7, 0x02CB, 0x02D9};

    return tone >= 1 && tone <= 5 ? marks[tone] : 0;
}

static size_t put(char *out, size_t at, const char *text)
{
    while(*text && at + 1 < IME_PINYIN_MAX) out[at++] = *text++;

    out[at] = 0;

    return at;
}

size_t ime_zhuyin_pinyin(const uint32_t parts[IME_ZHUYIN_PARTS], char *out)
{
    uint32_t    initial = parts[IME_ZHUYIN_INITIAL], medial = parts[IME_ZHUYIN_MEDIAL], final = parts[IME_ZHUYIN_FINAL];
    int         column = medial ? (int)(medial - FIRST_MEDIAL) + 1 : 0;
    const char *head   = initial ? initial_pinyin[initial - SYMBOL_FIRST] : "";
    const char *tail;

    out[0] = 0;

    if(final)
        tail = final_pinyin[final - FIRST_FINAL][column];
    else
        tail = column == 1 ? "i" : column == 2 ? "u" : column == 3 ? "v" : NULL;

    // ㄓ to ㄙ alone have the vowel i written after them.
    if(!medial && !final) tail = initial >= 0x3113 && initial <= LAST_INITIAL ? "i" : NULL;

    if(!tail) return 0;

    if(initial)
    {
        // ㄨㄥ after an initial is ong; ü after j, q and x is written u.
        bool jqx = initial >= 0x3110 && initial <= 0x3112;

        if(column == 3 && !jqx && initial != 0x310B && initial != 0x310C) return 0;

        size_t at = put(out, 0, head);

        if(jqx && tail[0] == 'v')
        {
            at = put(out, at, "u");
            tail++;
        }

        if(jqx && column != 1 && column != 3) return 0;

        return put(out, at, tail);
    }

    // Without an initial, i, u and ü are written with y and w.
    static const char *const alone[][2] = {
        {   "i",   "yi"},
        {  "ia",   "ya"},
        {  "io",   "yo"},
        {  "ie",   "ye"},
        { "iao",  "yao"},
        {  "iu",  "you"},
        { "ian",  "yan"},
        {  "in",  "yin"},
        {"iang", "yang"},
        { "ing", "ying"},
        {   "u",   "wu"},
        {  "ua",   "wa"},
        {  "uo",   "wo"},
        { "uai",  "wai"},
        {  "ui",  "wei"},
        { "uan",  "wan"},
        {  "un",  "wen"},
        {"uang", "wang"},
        { "ong", "weng"},
        {   "v",   "yu"},
        {  "ve",  "yue"},
        { "van", "yuan"},
        {  "vn",  "yun"},
        {"iong", "yong"},
    };

    for(size_t i = 0; i < sizeof(alone) / sizeof(alone[0]); i++)
    {
        const char *a = alone[i][0], *b = tail;

        while(*a && *a == *b) a++, b++;

        if(!*a && !*b) return put(out, 0, alone[i][1]);
    }

    return put(out, 0, tail);
}