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
 * @file console_tests.cpp
 * @brief Unit tests for lib/nls's console text: UTF-8 shown in a code page, and typed bytes given as UTF-8.
 */

#include <string>

#include <gtest/gtest.h>

#include <nls/console.h>

static std::string encode(const nls_codepage *cp, nls_utf8_stream *stream, const std::string &text)
{
    uint8_t out[256];
    size_t  n = nls_console_encode(cp, nullptr, stream, text.data(), text.size(), out);

    return std::string((const char *)out, n);
}

static std::string encode(uint16_t codepage, const std::string &text)
{
    nls_utf8_stream stream = {};
    std::string     shown  = encode(nls_codepage_find(codepage), &stream, text);
    uint8_t         rest[sizeof(stream.bytes)];
    size_t          n = nls_console_flush(nls_codepage_find(codepage), nullptr, &stream, rest);

    return shown + std::string((const char *)rest, n);
}

TEST(Console, AsciiPassesThrough) { EXPECT_EQ(encode(437, "Hello\r\n\tA\a"), "Hello\r\n\tA\a"); }

TEST(Console, CodePageCharacters)
{
    EXPECT_EQ(encode(437, "\xC3\xA9"), "\x82");  // é
    EXPECT_EQ(encode(850, "\xC3\xA9"), "\x82");
    EXPECT_EQ(encode(858, "\xE2\x82\xAC"), "\xD5");                  // € in 858
    EXPECT_EQ(encode(437, "\xE2\x94\x8C\xE2\x95\x90"), "\xDA\xCD");  // ┌═
}

TEST(Console, LowGlyphs)
{
    EXPECT_EQ(encode(437, "\xE2\x98\xBA"), "\x01");  // ☺
    EXPECT_EQ(encode(850, "\xE2\x86\x91"), "\x18");  // ↑
    EXPECT_EQ(encode(437, "\xE2\x8C\x82"), "\x7F");  // ⌂
    EXPECT_EQ(encode(437, "\xC2\xA7"), "\x15");      // § is the font's 15h in 437
}

TEST(Console, MissingCharacters)
{
    EXPECT_EQ(encode(437, "\xE2\x82\xAC"), "?");       // € lacks in 437
    EXPECT_EQ(encode(437, "\xC5\x81\xC3\x93"), "LO");  // Ł Ó: their letters
    EXPECT_EQ(encode(437, "\xE2\x80\x9Cx\xE2\x80\x9D"), "\"x\"");
    EXPECT_EQ(encode(437, "\xE2\x80\x94"), "-");
    EXPECT_EQ(encode(437, "\xE4\xB8\xAD\xF0\x9F\x98\x80"), "??");
    EXPECT_EQ(encode(437, "e\xCC\x81"), "e");        // A combining accent takes no cell.
    EXPECT_EQ(encode(437, "\xEF\xBB\xBFok"), "ok");  // Nor does a byte order mark.
}

TEST(Console, BoxDrawingFallback)
{
    // ╒ lacks in 850: the double corner; ┏ (heavy) lacks in both: the light one.
    EXPECT_EQ(encode(437, "\xE2\x95\x92"), "\xD5");
    EXPECT_EQ(encode(850, "\xE2\x95\x92"), "\xC9");
    EXPECT_EQ(encode(437, "\xE2\x94\x8F"), "\xDA");
    EXPECT_EQ(encode(437, "\xE2\x94\x81\xE2\x95\xB3"), "\xC4X");
}

TEST(Console, InvalidBytesAreCodePageBytes)
{
    EXPECT_EQ(encode(437, "\x82t\x82"), "\x82t\x82");
    EXPECT_EQ(encode(437, "\xC3("), "\xC3(");
    EXPECT_EQ(encode(437, "\xE0\x80\x80"), "\xE0\x80\x80");  // Overlong.
    EXPECT_EQ(encode(437, "\xFF\xC0\xC1"), "\xFF\xC0\xC1");
}

TEST(Console, SequencesCutBetweenWrites)
{
    const nls_codepage *cp     = nls_codepage_find(437);
    nls_utf8_stream     stream = {};

    EXPECT_EQ(encode(cp, &stream, "caf\xC3"), "caf");
    EXPECT_EQ(stream.count, 1);
    EXPECT_EQ(encode(cp, &stream, "\xA9!"), "\x82!");
    EXPECT_EQ(encode(cp, &stream, "\xE2"), "");
    EXPECT_EQ(encode(cp, &stream, "\x94"), "");
    EXPECT_EQ(encode(cp, &stream, "\x80"), "\xC4");
    EXPECT_EQ(stream.count, 0);

    // A sequence that does not go on is its bytes in the code page.
    EXPECT_EQ(encode(cp, &stream, "\xC3"), "");
    EXPECT_EQ(encode(cp, &stream, "A"), "\xC3"
                                        "A");

    uint8_t rest[sizeof(stream.bytes)];

    EXPECT_EQ(encode(cp, &stream, "x\xF0\x9F"), "x");
    EXPECT_EQ(nls_console_flush(cp, nullptr, &stream, rest), 2u);
    EXPECT_EQ(rest[0], 0xF0);
    EXPECT_EQ(stream.count, 0);
}

TEST(Console, LettersWithMarks)
{
    // 777's a with ogonek and acute is one byte, whether its marks come in the same write or the next (D059).
    const nls_codepage *cp     = nls_codepage_find(777);
    nls_utf8_stream     stream = {};
    uint8_t             rest[sizeof(stream.bytes)];

    EXPECT_EQ(encode(777, "\xC4\x85\xCC\x81!"), "\x89!");
    EXPECT_EQ(encode(777, "a\xCC\xA8\xCC\x81"), "\x89");  // NFD
    EXPECT_EQ(encode(777, "\xC4\x85\xCC\x80"), "\xDD");   // A mark it has not: none
    EXPECT_EQ(encode(437, "\xC4\x85\xCC\x81"), "a");      // Nor any other code page
    EXPECT_EQ(encode(777, "L\xCC\x83"), "\xA6");          // L with tilde
    EXPECT_EQ(encode(777, "LM"), "LM");
    EXPECT_EQ(encode(cp, &stream, "x\xC4\x85"), "x");  // It may go on
    EXPECT_EQ(encode(cp, &stream, "\xCC"), "");
    EXPECT_EQ(encode(cp, &stream, "\x81y"), "\x89y");
    EXPECT_EQ(encode(cp, &stream, "\xC4\x85"), "");
    EXPECT_EQ(encode(cp, &stream, " "), "\xDD ");  // It did not
    EXPECT_EQ(encode(cp, &stream, "\xC4\x85"), "");
    EXPECT_EQ(nls_console_flush(cp, nullptr, &stream, rest), 1u);  // Nor before a key is read
    EXPECT_EQ(rest[0], 0xDD);
    EXPECT_EQ(stream.count, 0);

    // Typed, the byte gives the letter and its marks.
    char out[NLS_CONSOLE_DECODE_MAX];

    ASSERT_EQ(nls_console_decode(cp, 0x89, out), 4u);
    EXPECT_EQ(std::string(out, 4), "\xC4\x85\xCC\x81");
}

TEST(Console, DecodeTypedBytes)
{
    const nls_codepage *cp437 = nls_codepage_find(437);
    const nls_codepage *cp858 = nls_codepage_find(858);
    char                out[4];

    EXPECT_EQ(nls_console_decode(cp437, 'a', out), 1u);
    EXPECT_EQ(out[0], 'a');
    ASSERT_EQ(nls_console_decode(cp437, 0x82, out), 2u);
    EXPECT_EQ(std::string(out, 2), "\xC3\xA9");
    ASSERT_EQ(nls_console_decode(cp858, 0xD5, out), 3u);
    EXPECT_EQ(std::string(out, 3), "\xE2\x82\xAC");
}

TEST(Console, SequenceLengths)
{
    EXPECT_EQ(nls_utf8_sequence_length('a'), 1u);
    EXPECT_EQ(nls_utf8_sequence_length(0x80), 1u);
    EXPECT_EQ(nls_utf8_sequence_length(0xC1), 1u);
    EXPECT_EQ(nls_utf8_sequence_length(0xC3), 2u);
    EXPECT_EQ(nls_utf8_sequence_length(0xE2), 3u);
    EXPECT_EQ(nls_utf8_sequence_length(0xF0), 4u);
    EXPECT_EQ(nls_utf8_sequence_length(0xF5), 1u);
}