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
 * @file kana.c
 * @brief Romaji, hiragana, katakana and half-width katakana.
 */

#include <ime/kana.h>

typedef struct
{
    const char     *romaji;
    const uint16_t *kana;
} romaji_entry;

/// Romaji and their hiragana, in the order of their letters.
// clang-format off
static const romaji_entry romaji_table[] = {
    {"a", u"あ"}, {"ba", u"ば"}, {"be", u"べ"}, {"bi", u"び"}, {"bo", u"ぼ"}, {"bu", u"ぶ"}, {"bya", u"びゃ"},
    {"bye", u"びぇ"}, {"byi", u"びぃ"}, {"byo", u"びょ"}, {"byu", u"びゅ"}, {"ca", u"か"}, {"ce", u"せ"}, {"cha", u"ちゃ"},
    {"che", u"ちぇ"}, {"chi", u"ち"}, {"cho", u"ちょ"}, {"chu", u"ちゅ"}, {"ci", u"し"}, {"co", u"こ"}, {"cu", u"く"},
    {"cya", u"ちゃ"}, {"cye", u"ちぇ"}, {"cyi", u"ちぃ"}, {"cyo", u"ちょ"}, {"cyu", u"ちゅ"}, {"da", u"だ"}, {"de", u"で"},
    {"dhi", u"でぃ"}, {"dhu", u"でゅ"}, {"di", u"ぢ"}, {"do", u"ど"}, {"du", u"づ"}, {"dwu", u"どぅ"}, {"dya", u"ぢゃ"},
    {"dye", u"ぢぇ"}, {"dyi", u"ぢぃ"}, {"dyo", u"ぢょ"}, {"dyu", u"ぢゅ"}, {"e", u"え"}, {"fa", u"ふぁ"}, {"fe", u"ふぇ"},
    {"fi", u"ふぃ"}, {"fo", u"ふぉ"}, {"fu", u"ふ"}, {"fyu", u"ふゅ"}, {"ga", u"が"}, {"ge", u"げ"}, {"gi", u"ぎ"},
    {"go", u"ご"}, {"gu", u"ぐ"}, {"gya", u"ぎゃ"}, {"gye", u"ぎぇ"}, {"gyi", u"ぎぃ"}, {"gyo", u"ぎょ"}, {"gyu", u"ぎゅ"},
    {"ha", u"は"}, {"he", u"へ"}, {"hi", u"ひ"}, {"ho", u"ほ"}, {"hu", u"ふ"}, {"hya", u"ひゃ"}, {"hye", u"ひぇ"},
    {"hyi", u"ひぃ"}, {"hyo", u"ひょ"}, {"hyu", u"ひゅ"}, {"i", u"い"}, {"ja", u"じゃ"}, {"je", u"じぇ"}, {"ji", u"じ"},
    {"jo", u"じょ"}, {"ju", u"じゅ"}, {"jya", u"じゃ"}, {"jye", u"じぇ"}, {"jyi", u"じぃ"}, {"jyo", u"じょ"}, {"jyu", u"じゅ"},
    {"ka", u"か"}, {"ke", u"け"}, {"ki", u"き"}, {"ko", u"こ"}, {"ku", u"く"}, {"kya", u"きゃ"}, {"kye", u"きぇ"},
    {"kyi", u"きぃ"}, {"kyo", u"きょ"}, {"kyu", u"きゅ"}, {"la", u"ぁ"}, {"le", u"ぇ"}, {"li", u"ぃ"}, {"lka", u"ゕ"},
    {"lke", u"ゖ"}, {"lo", u"ぉ"}, {"ltsu", u"っ"}, {"ltu", u"っ"}, {"lu", u"ぅ"}, {"lwa", u"ゎ"}, {"lya", u"ゃ"},
    {"lyo", u"ょ"}, {"lyu", u"ゅ"}, {"ma", u"ま"}, {"me", u"め"}, {"mi", u"み"}, {"mo", u"も"}, {"mu", u"む"},
    {"mya", u"みゃ"}, {"mye", u"みぇ"}, {"myi", u"みぃ"}, {"myo", u"みょ"}, {"myu", u"みゅ"}, {"n'", u"ん"}, {"na", u"な"},
    {"ne", u"ね"}, {"ni", u"に"}, {"nn", u"ん"}, {"no", u"の"}, {"nu", u"ぬ"}, {"nya", u"にゃ"}, {"nye", u"にぇ"},
    {"nyi", u"にぃ"}, {"nyo", u"にょ"}, {"nyu", u"にゅ"}, {"o", u"お"}, {"pa", u"ぱ"}, {"pe", u"ぺ"}, {"pi", u"ぴ"},
    {"po", u"ぽ"}, {"pu", u"ぷ"}, {"pya", u"ぴゃ"}, {"pye", u"ぴぇ"}, {"pyi", u"ぴぃ"}, {"pyo", u"ぴょ"}, {"pyu", u"ぴゅ"},
    {"qa", u"くぁ"}, {"qe", u"くぇ"}, {"qi", u"くぃ"}, {"qo", u"くぉ"}, {"ra", u"ら"}, {"re", u"れ"}, {"ri", u"り"},
    {"ro", u"ろ"}, {"ru", u"る"}, {"rya", u"りゃ"}, {"rye", u"りぇ"}, {"ryi", u"りぃ"}, {"ryo", u"りょ"}, {"ryu", u"りゅ"},
    {"sa", u"さ"}, {"se", u"せ"}, {"sha", u"しゃ"}, {"she", u"しぇ"}, {"shi", u"し"}, {"sho", u"しょ"}, {"shu", u"しゅ"},
    {"si", u"し"}, {"so", u"そ"}, {"su", u"す"}, {"sya", u"しゃ"}, {"sye", u"しぇ"}, {"syi", u"しぃ"}, {"syo", u"しょ"},
    {"syu", u"しゅ"}, {"ta", u"た"}, {"te", u"て"}, {"thi", u"てぃ"}, {"thu", u"てゅ"}, {"ti", u"ち"}, {"to", u"と"},
    {"tsa", u"つぁ"}, {"tse", u"つぇ"}, {"tsi", u"つぃ"}, {"tso", u"つぉ"}, {"tsu", u"つ"}, {"tu", u"つ"}, {"twu", u"とぅ"},
    {"tya", u"ちゃ"}, {"tye", u"ちぇ"}, {"tyi", u"ちぃ"}, {"tyo", u"ちょ"}, {"tyu", u"ちゅ"}, {"u", u"う"}, {"va", u"ゔぁ"},
    {"ve", u"ゔぇ"}, {"vi", u"ゔぃ"}, {"vo", u"ゔぉ"}, {"vu", u"ゔ"}, {"wa", u"わ"}, {"we", u"うぇ"}, {"wi", u"うぃ"},
    {"wo", u"を"}, {"wu", u"う"}, {"wye", u"ゑ"}, {"wyi", u"ゐ"}, {"xa", u"ぁ"}, {"xe", u"ぇ"}, {"xi", u"ぃ"},
    {"xka", u"ゕ"}, {"xke", u"ゖ"}, {"xn", u"ん"}, {"xo", u"ぉ"}, {"xtsu", u"っ"}, {"xtu", u"っ"}, {"xu", u"ぅ"},
    {"xwa", u"ゎ"}, {"xya", u"ゃ"}, {"xyo", u"ょ"}, {"xyu", u"ゅ"}, {"ya", u"や"}, {"ye", u"いぇ"}, {"yi", u"い"},
    {"yo", u"よ"}, {"yu", u"ゆ"}, {"za", u"ざ"}, {"ze", u"ぜ"}, {"zi", u"じ"}, {"zo", u"ぞ"}, {"zu", u"ず"},
    {"zya", u"じゃ"}, {"zye", u"じぇ"}, {"zyi", u"じぃ"}, {"zyo", u"じょ"}, {"zyu", u"じゅ"},
};
// clang-format on

#define ROMAJI_COUNT (sizeof(romaji_table) / sizeof(romaji_table[0]))

/// The full-width katakana of U+FF61 to U+FF9D, the half-width katakana of code page 932's single bytes A1h to DDh.
static const uint16_t halfwidth_kana[] =
    u"。「」、・ヲァィゥェォャュョッーアイウエオカキクケコサシスセソタチツテトナニヌネノハヒフヘ"
    u"ホマミムメモヤユヨラリルレロワン";

/// The first letter of each hiragana's romaji from ぁ (U+3041) to ん (U+3093), as SKK's okuri-ari readings use it.
static const char okuri_letters[] =
    "aaiiuueeookgkgkgkgkgszsjszszsztdtdttdtdtdnnnnnhbphbphbphbphbpmmmmmyyyyyyrrrrrwwwwwn";

#define HALFWIDTH_FIRST  0xFF61
#define HALFWIDTH_VOICED 0xFF9E
#define HALFWIDTH_SEMI   0xFF9F
#define HIRAGANA_FIRST   0x3041
#define HIRAGANA_LAST    0x3096
#define KATAKANA_OFFSET  0x60
#define VU_HIRAGANA      0x3094
#define VU_KATAKANA      0x30F4
#define U_HIRAGANA       0x3046

/** Compares @p length letters of @p text with an entry's romaji: <0, 0 or >0, and whether the entry starts with them.
 */
static int compare_romaji(const char *romaji, const char *text, size_t length, bool *prefix)
{
    size_t i = 0;

    *prefix = false;

    for(; i < length && romaji[i]; i++)
        if(romaji[i] != text[i]) return (unsigned char)romaji[i] < (unsigned char)text[i] ? -1 : 1;

    *prefix = i == length;

    if(i < length) return -1;

    return romaji[i] ? 1 : 0;
}

/** Looks up @p length letters: returns the exact entry or NULL, and whether a longer romaji starts with them. */
static const romaji_entry *find_romaji(const char *text, size_t length, bool *longer)
{
    const romaji_entry *exact = NULL;

    *longer = false;

    for(size_t i = 0; i < ROMAJI_COUNT; i++)
    {
        bool prefix;
        int  order = compare_romaji(romaji_table[i].romaji, text, length, &prefix);

        if(!order)
            exact = &romaji_table[i];
        else if(prefix)
            *longer = true;
    }

    return exact;
}

static bool is_vowel(char c) { return c == 'a' || c == 'i' || c == 'u' || c == 'e' || c == 'o'; }

static void drop(char *pending, size_t *length, size_t count)
{
    for(size_t i = count; i < *length; i++) pending[i - count] = pending[i];

    *length -= count;
}

size_t ime_romaji(char *pending, size_t *length, bool final, uint32_t *out, size_t max)
{
    size_t made = 0;

    while(*length && made < max)
    {
        bool                longer;
        const romaji_entry *exact = find_romaji(pending, *length, &longer);

        if(exact && (!longer || final))
        {
            for(const uint16_t *k = exact->kana; *k && made < max; k++) out[made++] = *k;

            *length = 0;
            break;
        }

        if(longer && !final) break;

        // n before a consonant is ん, and a doubled consonant a small tsu.
        if(pending[0] == 'n' && (*length == 1 || (!is_vowel(pending[1]) && pending[1] != 'y')))
        {
            out[made++] = 0x3093;
            drop(pending, length, 1);
            continue;
        }

        bool doubled =
            *length >= 2 && pending[0] == pending[1] && pending[0] >= 'b' && pending[0] <= 'z' && !is_vowel(pending[0]);

        if(doubled || (*length >= 2 && pending[0] == 't' && pending[1] == 'c'))
        {
            out[made++] = 0x3063;
            drop(pending, length, 1);
            continue;
        }

        // Letters that make no kana stay as they are, when no kana can follow them any more.
        if(*length == 1 && !final) break;

        out[made++] = (uint8_t)pending[0];
        drop(pending, length, 1);
    }

    return made;
}

uint32_t ime_katakana(uint32_t character)
{
    if(character >= HIRAGANA_FIRST && character <= HIRAGANA_LAST) return character + KATAKANA_OFFSET;

    if(character == 0x309D || character == 0x309E) return character + KATAKANA_OFFSET;

    return character;
}

uint32_t ime_hiragana(uint32_t character)
{
    if(character >= HIRAGANA_FIRST + KATAKANA_OFFSET && character <= HIRAGANA_LAST + KATAKANA_OFFSET)
        return character - KATAKANA_OFFSET;

    if(character == 0x30FD || character == 0x30FE) return character - KATAKANA_OFFSET;

    return character;
}

/** The half-width katakana of a full-width one or punctuation, without marks; 0 when there is none. */
static uint32_t plain_halfwidth(uint32_t katakana)
{
    for(uint32_t i = 0; halfwidth_kana[i]; i++)
        if(halfwidth_kana[i] == katakana) return HALFWIDTH_FIRST + i;

    return 0;
}

/** Whether a hiragana is a voiced one (+1) or semi-voiced one (+2) of the k, s, t and h rows. */
static int voicing(uint32_t hiragana, uint32_t *base)
{
    for(int marks = 1; marks <= 2; marks++)
    {
        uint32_t plain = hiragana - (uint32_t)marks;

        bool ksth = (plain >= 0x304B && plain <= 0x3062 && (plain - 0x304B) % 2 == 0) || plain == 0x3064 ||
                    plain == 0x3066 || plain == 0x3068;
        bool h    = plain >= 0x306F && plain <= 0x307B && (plain - 0x306F) % 3 == 0;

        if((marks == 1 && (ksth || h)) || (marks == 2 && h))
        {
            *base = plain;
            return marks;
        }
    }

    return 0;
}

size_t ime_halfwidth(uint32_t character, uint32_t out[2])
{
    uint32_t hiragana = ime_hiragana(character), base;

    if(hiragana == VU_HIRAGANA)
    {
        out[0] = plain_halfwidth(0x30A6);
        out[1] = HALFWIDTH_VOICED;
        return 2;
    }

    if(hiragana >= HIRAGANA_FIRST && hiragana <= HIRAGANA_LAST)
    {
        int marks = voicing(hiragana, &base);

        out[0] = plain_halfwidth(ime_katakana(marks ? base : hiragana));

        if(!out[0]) return 0;

        if(!marks) return 1;

        out[1] = marks == 1 ? HALFWIDTH_VOICED : HALFWIDTH_SEMI;
        return 2;
    }

    out[0] = plain_halfwidth(character);

    return out[0] ? 1 : 0;
}

uint32_t ime_from_halfwidth(uint32_t character, uint32_t previous, bool *replace)
{
    *replace = false;

    if(character == HALFWIDTH_VOICED || character == HALFWIDTH_SEMI)
    {
        uint32_t base, marks = character == HALFWIDTH_VOICED ? 1 : 2;

        if(previous == U_HIRAGANA && marks == 1)
        {
            *replace = true;
            return VU_HIRAGANA;
        }

        // Only the kana that take the mark: the plain one plus 1 or 2 must be a voiced kana of that kind.
        if(voicing(previous + marks, &base) == (int)marks && base == previous)
        {
            *replace = true;
            return previous + marks;
        }

        return character == HALFWIDTH_VOICED ? 0x309B : 0x309C;
    }

    if(character < HALFWIDTH_FIRST || character > HALFWIDTH_SEMI) return 0;

    return ime_hiragana(halfwidth_kana[character - HALFWIDTH_FIRST]);
}

uint32_t ime_fullwidth(char character)
{
    switch(character)
    {
        case ',':
            return 0x3001;
        case '.':
            return 0x3002;
        case '-':
            return 0x30FC;
        case '[':
            return 0x300C;
        case ']':
            return 0x300D;
        case '/':
            return 0x30FB;
        case '~':
            return 0x301C;
        case ' ':
            return 0x3000;
        default:
            break;
    }

    if(character > ' ' && character < 0x7F) return (uint32_t)character + 0xFEE0;

    return 0;
}

char ime_okuri_letter(uint32_t hiragana)
{
    if(hiragana < HIRAGANA_FIRST || hiragana > 0x3093) return 0;

    return okuri_letters[hiragana - HIRAGANA_FIRST];
}