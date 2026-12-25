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
 * @file nls_tests.cpp
 * @brief Unit tests for lib/nls.
 */

#include <cstring>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <nls/codepage.h>

TEST(CodePage, KnownCharacters)
{
    const nls_codepage *cp437 = nls_codepage_find(437);
    const nls_codepage *cp850 = nls_codepage_find(850);
    const nls_codepage *cp866 = nls_codepage_find(866);

    ASSERT_NE(cp437, nullptr);
    ASSERT_NE(cp850, nullptr);
    ASSERT_NE(cp866, nullptr);
    EXPECT_EQ(nls_codepage_find(1252), nullptr);

    EXPECT_EQ(nls_byte_to_unicode(cp437, 'A'), (uint32_t)'A');
    EXPECT_EQ(nls_byte_to_unicode(cp437, 0x80), 0x00C7u);  // C cedilla
    EXPECT_EQ(nls_byte_to_unicode(cp437, 0xC9), 0x2554u);  // Box drawing
    EXPECT_EQ(nls_byte_to_unicode(cp437, 0xE1), 0x00DFu);  // Sharp s
    EXPECT_EQ(nls_byte_to_unicode(cp850, 0x9B), 0x00F8u);  // o slash, where 437 has the cent sign
    EXPECT_EQ(nls_byte_to_unicode(cp866, 0x80), 0x0410u);  // Cyrillic A
}

TEST(CodePage, MsDosSet)
{
    static const struct
    {
        uint16_t number;
        uint8_t  byte;
        uint32_t unicode;
    } samples[] = {
        {737, 0x80, 0x0391}, // Greek capital alpha
        {855, 0x80, 0x0452}, // Cyrillic small dje
        {860, 0x84, 0x00E3}, // a tilde, where 437 has a diaeresis
        {861, 0x8B, 0x00D0}, // Eth
        {862, 0x80, 0x05D0}, // Hebrew alef
        {863, 0x84, 0x00C2}, // A circumflex
        {865, 0x9B, 0x00F8}, // o slash
        {869, 0x86, 0x0386}, // Greek capital alpha with tonos
    };

    for(const auto &sample : samples)
    {
        const nls_codepage *cp = nls_codepage_find(sample.number);

        ASSERT_NE(cp, nullptr) << sample.number;
        EXPECT_EQ(nls_byte_to_unicode(cp, sample.byte), sample.unicode) << sample.number;
    }
}

TEST(CodePage, KeyboardLayoutSet)
{
    // The code pages of the FreeDOS keyboard layouts that MS-DOS did not have.
    static const struct
    {
        uint16_t number;
        uint8_t  byte;
        uint32_t unicode;
    } samples[] = {
        { 775, 0x80, 0x0106}, // C acute, Baltic
        { 775, 0xD0, 0x0105}, // a ogonek
        { 808, 0xFD, 0x20AC}, // Euro sign, where 866 has the currency sign
        { 848, 0xFD, 0x20AC}, // Euro sign
        { 849, 0xFD, 0x0491}, // Ukrainian ghe with upturn
        { 853, 0x86, 0x0109}, // c circumflex, Esperanto
        { 859, 0xD5, 0x20AC}, // Euro sign, Latin-9
        { 864, 0xC1, 0xFE80}, // Arabic hamza, isolated form
        { 872, 0xCF, 0x20AC}, // Euro sign
        {1125, 0xF2, 0x0490}, // Ukrainian capital ghe with upturn
        {1131, 0xF6, 0x040E}, // Belarusian capital short u
    };

    for(const auto &sample : samples)
    {
        const nls_codepage *cp = nls_codepage_find(sample.number);

        ASSERT_NE(cp, nullptr) << sample.number;
        EXPECT_EQ(nls_byte_to_unicode(cp, sample.byte), sample.unicode) << sample.number;
    }

    // Code page 864's ASCII half stays ASCII: 0x25 is the percent sign, not the Arabic one.
    EXPECT_EQ(nls_byte_to_unicode(nls_codepage_find(864), 0x25), (uint32_t)'%');
    EXPECT_EQ(nls_byte_upper(nls_codepage_find(775), 0xD0), 0xB5);  // A ogonek
}

TEST(CodePage, FreeDosOwnCodePages)
{
    // FreeDOS's own code pages, from DOSBox Staging's mapping checked against the CPIDOS fonts.
    static const struct
    {
        uint16_t number;
        uint8_t  byte;
        uint32_t unicode;
    } samples[] = {
        {  899, 0x80, 0x0531}, // Armenian capital ayb
        {  899, 0xDC, 0x058E}, // Armenian left-facing eternity sign
        {30002, 0xF2, 0x0492}, // Tajik capital ghe with stroke
        {30002, 0xFD, 0x20AC}, // Euro sign, where the font has it rather than the table
        {30006, 0x80, 0x1EA0}, // Vietnamese capital A with dot below
        {30034, 0x80, 0x13A0}, // Cherokee letter a
        {58152, 0xF2, 0x04E8}, // Kazakh capital barred o
        {59829, 0x80, 0x10D0}, // Georgian letter an
        {60853, 0x80, 0x1C90}, // Georgian Mtavruli capital an
        {60258, 0xF2, 0x0130}, // Azeri capital I with dot above
        {62306, 0xF4, 0x049A}, // Uzbek capital ka with descender
        {  773, 0xB5, 0x00B1}, // Plus-minus sign, where the font has code page 775's symbols
        { 3021, 0x80, 0x0410}, // Bulgarian MIK: Cyrillic capital a
    };

    for(const auto &sample : samples)
    {
        const nls_codepage *cp = nls_codepage_find(sample.number);

        ASSERT_NE(cp, nullptr) << sample.number;
        EXPECT_EQ(nls_byte_to_unicode(cp, sample.byte), sample.unicode) << sample.number;
    }

    // Letters Unicode has no character for have no single character: they are a letter and its marks (D059).
    EXPECT_EQ(nls_byte_to_unicode(nls_codepage_find(30003), 0xA6), NLS_REPLACEMENT_CHARACTER);
    EXPECT_EQ(nls_byte_upper(nls_codepage_find(60853), 0xA0), 0x80);  // Mkhedruli an to Mtavruli
}

TEST(CodePage, RoundTrips)
{
    for(unsigned i = 0; i < nls_codepage_count; i++)
    {
        const nls_codepage *cp = &nls_codepages[i];

        for(int b = 0; b < 256; b++)
        {
            uint32_t u = nls_byte_to_unicode(cp, (uint8_t)b);
            uint8_t  back;

            if(u == NLS_REPLACEMENT_CHARACTER) continue;

            ASSERT_TRUE(nls_unicode_to_byte(cp, u, &back)) << cp->number << " " << b;
            EXPECT_EQ(back, b) << cp->number;
        }
    }

    // A byte that stands for a letter and its marks converts back to itself, from NFC and from NFD (D059).
    unsigned sequences = 0;

    for(unsigned i = 0; i < nls_codepage_count; i++)
    {
        const nls_codepage *cp = &nls_codepages[i];

        for(const uint16_t *entry = cp->sequences; entry && entry[0]; entry += 2 + entry[1])
        {
            uint32_t characters[NLS_SEQUENCE_MAX];
            uint8_t  back = 0;

            for(unsigned k = 0; k < entry[1]; k++) characters[k] = entry[2 + k];

            ASSERT_LE(entry[1], NLS_SEQUENCE_MAX);
            EXPECT_EQ(nls_byte_to_unicode(cp, (uint8_t)entry[0]), NLS_REPLACEMENT_CHARACTER) << cp->number;
            ASSERT_EQ(nls_characters_to_byte(cp, characters, entry[1], &back), entry[1]) << cp->number;
            EXPECT_EQ(back, entry[0]) << cp->number;
            EXPECT_GE(nls_byte_to_characters(cp, (uint8_t)entry[0], characters), 2u) << cp->number;
            sequences++;
        }
    }

    EXPECT_GT(sequences, 270u);

    uint8_t byte;

    EXPECT_FALSE(nls_unicode_to_byte(nls_codepage_find(437), 0x0410, &byte)) << "no Cyrillic in 437";
}

TEST(CodePage, UpperCase)
{
    const nls_codepage *cp437 = nls_codepage_find(437);

    EXPECT_EQ(nls_byte_upper(cp437, 'a'), 'A');
    EXPECT_EQ(nls_byte_upper(cp437, '1'), '1');
    EXPECT_EQ(nls_byte_upper(cp437, 0x81), 0x9A);  // u diaeresis
    EXPECT_EQ(nls_byte_upper(cp437, 0x87), 0x80);  // c cedilla
    EXPECT_EQ(nls_byte_upper(cp437, 0xE1), 0xE1);  // Sharp s has no single upper case
}

TEST(Unicode, UpperCase)
{
    EXPECT_EQ(nls_unicode_upper('q'), (uint32_t)'Q');
    EXPECT_EQ(nls_unicode_upper(0xE9), 0xC9u);
    EXPECT_EQ(nls_unicode_upper(0xF7), 0xF7u);
    EXPECT_EQ(nls_unicode_upper(0xFF), 0x178u);
    EXPECT_EQ(nls_unicode_upper(0x107), 0x106u);  // c acute
    EXPECT_EQ(nls_unicode_upper(0x142), 0x141u);  // l stroke
    EXPECT_EQ(nls_unicode_upper(0x3C2), 0x3A3u);  // final sigma
    EXPECT_EQ(nls_unicode_upper(0x3B1), 0x391u);  // alpha
    EXPECT_EQ(nls_unicode_upper(0x44F), 0x42Fu);  // ya
    EXPECT_EQ(nls_unicode_upper(0x451), 0x401u);  // yo
    EXPECT_EQ(nls_unicode_upper(0x4E00), 0x4E00u);
}

TEST(Utf8, DecodeAndEncode)
{
    uint32_t c;

    EXPECT_EQ(nls_utf8_decode("A", 1, &c), 1u);
    EXPECT_EQ(c, (uint32_t)'A');
    EXPECT_EQ(nls_utf8_decode("\xC3\xA9", 2, &c), 2u);
    EXPECT_EQ(c, 0xE9u);
    EXPECT_EQ(nls_utf8_decode("\xE2\x82\xAC", 3, &c), 3u);
    EXPECT_EQ(c, 0x20ACu);
    EXPECT_EQ(nls_utf8_decode("\xF0\x9F\x98\x80", 4, &c), 4u);
    EXPECT_EQ(c, 0x1F600u);

    EXPECT_EQ(nls_utf8_decode("\xC0\x80", 2, &c), 0u) << "overlong";
    EXPECT_EQ(nls_utf8_decode("\xED\xA0\x80", 3, &c), 0u) << "surrogate";
    EXPECT_EQ(nls_utf8_decode("\xE2\x82", 2, &c), 0u) << "cut short";
    EXPECT_EQ(nls_utf8_decode("\x80", 1, &c), 0u) << "continuation byte";

    char out[4];

    EXPECT_EQ(nls_utf8_encode(0x20AC, out), 3u);
    EXPECT_EQ(std::string(out, 3), "\xE2\x82\xAC");
    EXPECT_EQ(nls_utf8_encode(0xD800, out), 0u);
}

TEST(Utf16, Conversions)
{
    const uint16_t in[] = {'C', 0xE9, 0xD83D, 0xDE00, 0xD800, 'x', 0};
    char           out[32];

    EXPECT_EQ(nls_utf16_to_utf8(in, 7, out, sizeof(out)), 1u + 2 + 4 + 3 + 1);
    EXPECT_STREQ(out, "C\xC3\xA9\xF0\x9F\x98\x80\xEF\xBF\xBDx");

    uint16_t units[8];

    EXPECT_EQ(nls_utf8_to_utf16("C\xC3\xA9\xF0\x9F\x98\x80", units, 8), 4u);
    EXPECT_EQ(units[1], 0xE9);
    EXPECT_EQ(units[2], 0xD83D);
    EXPECT_EQ(units[3], 0xDE00);
    EXPECT_EQ(nls_utf8_to_utf16("abc", units, 2), (size_t)-1) << "does not fit";
    EXPECT_EQ(nls_utf8_to_utf16("\xC3", units, 8), (size_t)-1) << "malformed";

    char small[4];

    EXPECT_EQ(nls_utf16_to_utf8(in, 7, small, sizeof(small)), 11u);
    EXPECT_STREQ(small, "C\xC3\xA9") << "truncated on a character boundary is not required, only terminated";
}

TEST(Utf8, CaseInsensitiveCompare)
{
    EXPECT_EQ(nls_utf8_casecmp("Long File Name.txt", "LONG FILE NAME.TXT"), 0);
    EXPECT_EQ(nls_utf8_casecmp("caf\xC3\xA9", "CAF\xC3\x89"), 0);
    EXPECT_EQ(nls_utf8_casecmp("\xD0\xB4\xD0\xBE\xD1\x81", "\xD0\x94\xD0\x9E\xD0\xA1"), 0);  // dos in Cyrillic
    EXPECT_LT(nls_utf8_casecmp("a", "b"), 0);
    EXPECT_GT(nls_utf8_casecmp("abc", "ab"), 0);
}

TEST(CodePage, LettersWithMarksUnicodeLacks)
{
    // 777's a with ogonek and acute: its NFC, a with ogonek and the acute, and its NFD.
    const nls_codepage *cp777 = nls_codepage_find(777);
    uint32_t            characters[NLS_SEQUENCE_MAX];
    uint8_t             byte = 0;

    ASSERT_EQ(nls_byte_to_characters(cp777, 0x89, characters), 2u);
    EXPECT_EQ(characters[0], 0x0105u);
    EXPECT_EQ(characters[1], 0x0301u);
    uint8_t ogonek = 0;

    ASSERT_TRUE(nls_unicode_to_byte(cp777, 0x0105, &ogonek));
    EXPECT_EQ(ogonek, 0xDD);
    EXPECT_EQ(nls_byte_to_characters(cp777, ogonek, characters), 1u);  // a with ogonek alone
    EXPECT_EQ(characters[0], 0x0105u);
    EXPECT_EQ(nls_byte_to_characters(cp777, 'A', characters), 1u);

    const uint32_t nfd[] = {'a', 0x0328, 0x0301, 'x'};

    EXPECT_EQ(nls_characters_to_byte(cp777, nfd, 4, &byte), 3u);
    EXPECT_EQ(byte, 0x89);

    const uint32_t ogonek_tilde[] = {0x0105, 0x0303};

    EXPECT_EQ(nls_characters_to_byte(cp777, ogonek_tilde, 2, &byte), 2u);
    EXPECT_EQ(byte, 0xB5);
    EXPECT_EQ(nls_characters_to_byte(cp777, ogonek_tilde, 1, &byte), 1u);  // The letter alone: its own byte
    EXPECT_EQ(byte, 0xDD);

    const uint32_t ogonek_grave[] = {0x0105, 0x0300};  // Not in 777: the letter, and the mark left over

    EXPECT_EQ(nls_characters_to_byte(cp777, ogonek_grave, 2, &byte), 1u);
    EXPECT_EQ(byte, 0xDD);

    const uint32_t cyrillic[] = {0x0410};

    EXPECT_EQ(nls_characters_to_byte(cp777, cyrillic, 1, &byte), 0u);
    EXPECT_TRUE(nls_is_combining(0x0301));
    EXPECT_TRUE(nls_is_combining(0x1DC4));
    EXPECT_FALSE(nls_is_combining('a'));

    // Upper case keeps the marks: 777's a with ogonek and acute to the capital one.
    EXPECT_EQ(nls_byte_upper(cp777, 0x89), 0xED);
    EXPECT_EQ(nls_byte_upper(nls_codepage_find(30016), 0xD5), 0xD4);  // Cyrillic ya with macron
}

TEST(CodePage, LettersWithMarksInUtf8)
{
    const nls_codepage *cp777   = nls_codepage_find(777);
    const nls_codepage *cp30029 = nls_codepage_find(30029);
    char                out[32];
    size_t              count = 0;

    // 777's 89h and B5h: a with ogonek and acute, then tilde.
    EXPECT_EQ(nls_codepage_to_utf8(cp777, "\x89-\xB5", 3, out, sizeof(out)), 9u);
    EXPECT_STREQ(out, "\xC4\x85\xCC\x81-\xC4\x85\xCC\x83");
    EXPECT_EQ(nls_codepage_to_utf8(cp777, "\x89", 1, out, 4), 0u) << "a letter and its marks fit whole or not at all";

    EXPECT_EQ(nls_codepage_encode_utf8(cp777, nullptr, "\xC4\x85\xCC\x81x", 5, out, &count), 4u);
    EXPECT_EQ(count, 1u);
    EXPECT_EQ((uint8_t)out[0], 0x89);
    EXPECT_EQ(nls_codepage_encode_utf8(cp777, nullptr, "a\xCC\xA8\xCC\x81", 5, out, &count), 5u);  // NFD
    EXPECT_EQ((uint8_t)out[0], 0x89);
    EXPECT_EQ(nls_codepage_encode_utf8(cp777, nullptr, "\xC4\x85", 2, out, &count), 2u);
    EXPECT_EQ((uint8_t)out[0], 0xDD);
    EXPECT_EQ(nls_codepage_encode_utf8(cp777, nullptr, "\xD0\x90", 2, out, &count), 0u);
    EXPECT_EQ(nls_codepage_encode_utf8(cp777, nullptr, "\xFF", 1, out, &count), 0u);

    // 30029's open e with macron below and acute, in NFC, which is its NFD too.
    EXPECT_EQ(nls_codepage_encode_utf8(cp30029, nullptr, "\xC9\x9B\xCC\xB1\xCC\x81", 6, out, &count), 6u);
    EXPECT_EQ((uint8_t)out[0], 0xC6);
}

TEST(CodePage, NamesACodePageSpells)
{
    const nls_codepage *cp437 = nls_codepage_find(437), *cp737 = nls_codepage_find(737);
    const char          greek[] = "\xCE\x91\xCE\xBB\xCF\x86\xCE\xB1.txt";  // Αλφα.txt

    // A name is spelled when the code page has each of its characters, which a name shown with ? for one is not.
    EXPECT_TRUE(nls_codepage_spells_utf8(cp437, nullptr, "README.TXT", 10));
    EXPECT_TRUE(nls_codepage_spells_utf8(cp437, nullptr, "Caf\xC3\xA9.txt", 9));
    EXPECT_TRUE(nls_codepage_spells_utf8(cp437, nullptr, "", 0));
    EXPECT_FALSE(nls_codepage_spells_utf8(cp437, nullptr, greek, sizeof(greek) - 1));
    EXPECT_TRUE(nls_codepage_spells_utf8(cp737, nullptr, greek, sizeof(greek) - 1));
    EXPECT_FALSE(nls_codepage_spells_utf8(cp437, nullptr, "\xE6\x97\xA5.txt", 7));  // 日.txt
    EXPECT_FALSE(nls_codepage_spells_utf8(nullptr, nullptr, "a", 1));

    // A letter and its marks where one byte stands for them (D059); a decomposed é is not 437's 82h, which typing it
    // gives, so it is not spelled.
    EXPECT_FALSE(nls_codepage_spells_utf8(cp437, nullptr, "Cafe\xCC\x81", 6));
    EXPECT_TRUE(nls_codepage_spells_utf8(nls_codepage_find(777), nullptr, "a\xCC\xA8\xCC\x81", 5));

    // Malformed text is not.
    EXPECT_FALSE(nls_codepage_spells_utf8(cp437, nullptr, "\xFF", 1));
    EXPECT_FALSE(nls_codepage_spells_utf8(cp437, nullptr, "\xC3", 1));
}

TEST(CodePage, GlyphsTheFontsLeaveOpen)
{
    // What the fonts DOS64 loads show (D059): 30027's breves, which its layout types with the breve dead key.
    const nls_codepage *cp30027 = nls_codepage_find(30027);
    uint32_t            characters[NLS_SEQUENCE_MAX];

    EXPECT_EQ(nls_byte_to_unicode(cp30027, 0xF4), 0x016Du);  // u with breve
    EXPECT_EQ(nls_byte_to_unicode(cp30027, 0xF6), 0x016Cu);
    ASSERT_EQ(nls_byte_to_characters(cp30027, 0xE7, characters), 2u);
    EXPECT_EQ(characters[0], 0x025Bu);  // open e
    EXPECT_EQ(characters[1], 0x0306u);
    ASSERT_EQ(nls_byte_to_characters(cp30027, 0xFC, characters), 2u);
    EXPECT_EQ(characters[0], 0x0254u);  // open o
    EXPECT_EQ(characters[1], 0x0306u);

    // The font's undecided ones: small theta and reversed open e in 777 and 778, Ukrainian I in 30012.
    EXPECT_EQ(nls_byte_to_unicode(nls_codepage_find(777), 0xCB), 0x03B8u);
    EXPECT_EQ(nls_byte_to_unicode(nls_codepage_find(778), 0xCB), 0x03B8u);
    EXPECT_EQ(nls_byte_to_unicode(nls_codepage_find(778), 0xC2), 0x025Cu);
    EXPECT_EQ(nls_byte_to_unicode(nls_codepage_find(30012), 0xCF), 0x0406u);

    // 30016's Mansi vowels with a macron are Cyrillic letters with the mark.
    ASSERT_EQ(nls_byte_to_characters(nls_codepage_find(30016), 0xDC, characters), 2u);
    EXPECT_EQ(characters[0], 0x0415u);
}

TEST(CodePage, FreeDosFontsOfIbmCodePages)
{
    // FreeDOS's fonts of IBM's code pages, which DOS64 shows: the euro sign and the symbols they add (D059).
    EXPECT_EQ(nls_byte_to_unicode(nls_codepage_find(852), 0xAA), 0x20ACu);
    EXPECT_EQ(nls_byte_to_unicode(nls_codepage_find(853), 0xAA), 0x20ACu);
    EXPECT_EQ(nls_byte_to_unicode(nls_codepage_find(853), 0xD0), 0x00A2u);
    EXPECT_EQ(nls_byte_to_unicode(nls_codepage_find(853), 0xFB), 0x20B7u);
    EXPECT_EQ(nls_byte_to_unicode(nls_codepage_find(856), 0xAD), 0x20ACu);
    EXPECT_EQ(nls_byte_to_unicode(nls_codepage_find(856), 0x9F), 0x20AAu);
    EXPECT_EQ(nls_byte_to_unicode(nls_codepage_find(857), 0xD5), 0x20ACu);
    EXPECT_EQ(nls_byte_to_unicode(nls_codepage_find(869), 0x87), 0x20ACu);
    EXPECT_EQ(nls_byte_to_unicode(nls_codepage_find(1125), 0xFA), 0x00F7u);
    EXPECT_EQ(nls_byte_to_unicode(nls_codepage_find(1125), 0xFB), 0x00B1u);
}

TEST(CodePage, MovedAscii)
{
    // 60258's font has the dotted capital I at 49h and the I at F2h (D051, D059).
    uint8_t ascii = 0, moved = 0;

    EXPECT_TRUE(nls_codepage_moved_ascii(60258, &ascii, &moved));
    EXPECT_EQ(ascii, 'I');
    EXPECT_EQ(moved, 0xF2);
    EXPECT_FALSE(nls_codepage_moved_ascii(58210, &ascii, &moved));
}

TEST(CodePage, UpperCaseOfFreeDosLetters)
{
    // The African, IPA and Vietnamese letters of FreeDOS's code pages fold for long names (D059).
    EXPECT_EQ(nls_unicode_upper(0x025B), 0x0190u);  // Open e
    EXPECT_EQ(nls_unicode_upper(0x0254), 0x0186u);  // Open o
    EXPECT_EQ(nls_unicode_upper(0x1EB9), 0x1EB8u);  // E with dot below
    EXPECT_EQ(nls_unicode_upper(0x01EB), 0x01EAu);  // O with ogonek
    EXPECT_EQ(nls_unicode_upper(0x01D4), 0x01D3u);  // U with caron
    EXPECT_EQ(nls_unicode_upper(0x1E96), 0x1E96u);  // h with line below has no capital
    EXPECT_EQ(nls_utf8_casecmp("\xC9\x9B\xCC\x86\xC5\xAD.txt", "\xC6\x90\xCC\x86\xC5\xAC.TXT"), 0);
}