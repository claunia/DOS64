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
 * @file normalize_tests.cpp
 * @brief Unit tests for lib/nls's canonical decomposition, as HFS Plus makes it, and NFC's composition.
 */

#include <string>

#include <gtest/gtest.h>

#include <nls/normalize.h>

namespace
{
std::string Decompose(const std::string &text)
{
    char   out[256];
    size_t length = nls_utf8_decompose(text.data(), text.size(), out, sizeof(out));

    return length == (size_t)-1 ? std::string("(failed)") : std::string(out, length);
}

std::string Compose(const std::string &text)
{
    char   out[256];
    size_t length = nls_utf8_compose(text.data(), text.size(), out, sizeof(out));

    return length == (size_t)-1 ? std::string("(failed)") : std::string(out, length);
}
}  // namespace

// A letter with one mark, as DOS writes it and as a Mac keeps it.
TEST(Normalize, LatinLetters)
{
    EXPECT_EQ("CAFE\xCC\x81.TXT", Decompose("CAF\xC3\x89.TXT"));
    EXPECT_EQ("CAF\xC3\x89.TXT", Compose("CAFE\xCC\x81.TXT"));
    EXPECT_EQ("Cafe\xCC\x81 cre\xCC\x80me", Decompose("Caf\xC3\xA9 cr\xC3\xA8me"));
    EXPECT_EQ("A\xCC\x8Ao", Decompose("\xC3\x85o"));
    EXPECT_EQ("plain.txt", Decompose("plain.txt"));
    EXPECT_EQ("plain.txt", Compose("plain.txt"));
}

// Characters of more than two parts decompose completely, and the marks come in canonical order.
TEST(Normalize, SeveralMarks)
{
    uint32_t parts[NLS_DECOMPOSE_MAX];

    // Greek small iota with dialytika and tonos (code pages 737 and 869).
    ASSERT_EQ(3u, nls_decompose(0x0390, parts));
    EXPECT_EQ(0x03B9u, parts[0]);
    EXPECT_EQ(0x0308u, parts[1]);
    EXPECT_EQ(0x0301u, parts[2]);
    EXPECT_EQ("\xCE\x90", Compose("\xCE\xB9\xCC\x88\xCC\x81"));

    // Marks out of order are put in canonical order (dot below, class 220, before circumflex, class 230).
    EXPECT_EQ("e\xCC\xA3\xCC\x82", Decompose("e\xCC\x82\xCC\xA3"));
    EXPECT_EQ(220, nls_combining_class(0x0323));
    EXPECT_EQ(230, nls_combining_class(0x0302));
    EXPECT_EQ(0, nls_combining_class('e'));
}

// A mark blocked by another of the same class stays apart.
TEST(Normalize, BlockedMarks)
{
    // e, acute, acute: the first composes, the second cannot.
    EXPECT_EQ("\xC3\xA9\xCC\x81", Compose("e\xCC\x81\xCC\x81"));
    // A mark with no letter before it is left as it is.
    EXPECT_EQ("\xCC\x81x", Compose("\xCC\x81x"));
}

// Hangul syllables by Unicode's algorithm, with and without a trailing consonant.
TEST(Normalize, Hangul)
{
    uint32_t parts[NLS_DECOMPOSE_MAX];

    ASSERT_EQ(3u, nls_decompose(0xD55C, parts));  // HAN
    EXPECT_EQ(0x1112u, parts[0]);
    EXPECT_EQ(0x1161u, parts[1]);
    EXPECT_EQ(0x11ABu, parts[2]);
    ASSERT_EQ(2u, nls_decompose(0xAC00, parts));  // GA
    EXPECT_EQ(0xD55Cu, nls_compose(nls_compose(0x1112, 0x1161), 0x11AB));
    // HANGUL, two syllables.
    EXPECT_EQ("\xE1\x84\x92\xE1\x85\xA1\xE1\x86\xAB\xE1\x84\x80\xE1\x85\xB3\xE1\x86\xAF",
              Decompose("\xED\x95\x9C\xEA\xB8\x80"));
    EXPECT_EQ("\xED\x95\x9C\xEA\xB8\x80",
              Compose("\xE1\x84\x92\xE1\x85\xA1\xE1\x86\xAB\xE1\x84\x80\xE1\x85\xB3\xE1\x86\xAF"));
}

// Kana with voiced marks (code page 932), which the encoder needs whole.
TEST(Normalize, Kana)
{
    EXPECT_EQ("\xE3\x81\x8B\xE3\x82\x99", Decompose("\xE3\x81\x8C"));  // GA
    EXPECT_EQ("\xE3\x81\x8C", Compose("\xE3\x81\x8B\xE3\x82\x99"));
    EXPECT_EQ("\xE3\x83\x8F\xE3\x82\x9A", Decompose("\xE3\x83\x91"));  // PA
}

// HFS Plus leaves U+2000 to U+2FFF and the CJK compatibility ideographs whole; singletons never compose.
TEST(Normalize, HfsExclusions)
{
    uint32_t parts[NLS_DECOMPOSE_MAX];

    ASSERT_EQ(1u, nls_decompose(0xF900, parts));  // a compatibility ideograph of code page 949
    EXPECT_EQ(0xF900u, parts[0]);
    ASSERT_EQ(1u, nls_decompose(0x2126, parts));  // OHM SIGN
    EXPECT_EQ(0x2126u, parts[0]);
    EXPECT_EQ(0u, nls_compose(0x03A9, 0));
    // GREEK QUESTION MARK is in no code page of DOS64's: the tables leave it as it is.
    EXPECT_EQ("\xCD\xBE", Decompose("\xCD\xBE"));
}

// Malformed text and text that does not fit fail.
TEST(Normalize, Failures)
{
    char out[4];

    EXPECT_EQ((size_t)-1, nls_utf8_decompose("\xC3", 1, out, sizeof(out)));
    EXPECT_EQ((size_t)-1, nls_utf8_decompose("\xC3\x89\xC3\x89", 4, out, sizeof(out)));
    EXPECT_EQ(3u, nls_utf8_decompose("\xC3\x89", 2, out, sizeof(out)));
    EXPECT_EQ((size_t)-1, nls_utf8_compose("abcd", 4, out, sizeof(out)));
    EXPECT_EQ(0u, nls_utf8_compose("", 0, out, sizeof(out)));
    EXPECT_EQ(0, out[0]);
}