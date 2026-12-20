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
 * @file hashdeep_tests.cpp
 * @brief MD5DEEP's hashes against the host's tools' values, and its known hashes' formats and comparisons.
 */

#include <gtest/gtest.h>
#include <cstring>
#include <string>

#include "hashes.h"
#include "known.h"

namespace
{

/** The hashes of @p text in every algorithm. */
void hash_all(const std::string &text, char out[HASH_COUNT][HASH_TEXT])
{
    hash_state state;

    hash_start(&state, (1u << HASH_COUNT) - 1);
    hash_update(&state, text.data(), text.size());
    hash_finish(&state, out);
}

}  // namespace

TEST(HashdeepHashes, AgreeWithMd5sumSha1sumSha256sumAndXxhsum)
{
    char out[HASH_COUNT][HASH_TEXT];

    hash_all("abc", out);
    EXPECT_STREQ(out[HASH_MD5], "900150983cd24fb0d6963f7d28e17f72");
    EXPECT_STREQ(out[HASH_SHA1], "a9993e364706816aba3e25717850c26c9cd0d89d");
    EXPECT_STREQ(out[HASH_SHA256], "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    EXPECT_STREQ(out[HASH_XXH64], "44bc2cf5ad770999");

    hash_all("", out);
    EXPECT_STREQ(out[HASH_XXH64], "ef46db3751d8e999");
}

TEST(HashdeepHashes, ComputesOnlyTheSetAndInPieces)
{
    char       out[HASH_COUNT][HASH_TEXT];
    hash_state state;

    hash_start(&state, 1u << HASH_SHA256);
    hash_update(&state, "a", 1);
    hash_update(&state, "bc", 2);
    hash_finish(&state, out);
    EXPECT_STREQ(out[HASH_SHA256], "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    EXPECT_STREQ(out[HASH_MD5], "");
}

TEST(HashdeepHashes, ParsesTheListsOfMinusC)
{
    unsigned set;

    EXPECT_TRUE(hash_parse_list("md5,sha256", &set));
    EXPECT_EQ(set, (1u << HASH_MD5) | (1u << HASH_SHA256));
    EXPECT_TRUE(hash_parse_list("xxh64", &set));
    EXPECT_EQ(set, 1u << HASH_XXH64);
    EXPECT_FALSE(hash_parse_list("tiger", &set));
    EXPECT_FALSE(hash_parse_list("", &set));
}

TEST(HashdeepKnown, ReadsHashdeepsFormatAsHashdeepWritesIt)
{
    known_set   known;
    std::string text = "%%%% HASHDEEP-1.0\n"
                       "%%%% size,md5,sha256,filename\n"
                       "## Invoked from: /tmp\n"
                       "## $ hashdeep -c md5,sha256 -r -l d\n"
                       "## \n"
                       "6,9f9f90dbe3e5ee1218c86b8839db1995,"
                       "b6a98d9ce9a2d9149288fa3df42d377c3e42737afdcdaf714e33c0a100b51060,d/a.txt\n"
                       "5,f0cf2a92516045024a0c99147b28f05b,"
                       "f2c82decdd7181cf98945929a62598db7e6b477e11f6e0eb0ae97020eff151ad,d/with,comma.txt\r\n";

    known_init(&known);
    ASSERT_EQ(known_add_text(&known, text.data(), text.size()), 2);
    EXPECT_EQ(known.set, (1u << HASH_MD5) | (1u << HASH_SHA256));
    EXPECT_EQ(known.entries[0].size, 6u);
    EXPECT_STREQ(known.entries[0].name, "d/a.txt");
    EXPECT_STREQ(known.entries[1].name, "d/with,comma.txt");
    EXPECT_EQ(known.entries[1].hash[HASH_SHA1], nullptr);
    known_free(&known);
}

TEST(HashdeepKnown, ReadsMd5deepsLinesWithAndWithoutSizes)
{
    known_set   known;
    std::string text = "9f9f90dbe3e5ee1218c86b8839db1995  /tmp/d/a.txt\n"
                       "         6  9f9f90dbe3e5ee1218c86b8839db1995  /tmp/d/b.txt\n"
                       "a9993e364706816aba3e25717850c26c9cd0d89d *star.txt\n"
                       "1234567890123456  digits.txt\n";

    known_init(&known);
    ASSERT_EQ(known_add_text(&known, text.data(), text.size()), 4);
    EXPECT_EQ(known.entries[0].size, KNOWN_NO_SIZE);
    EXPECT_EQ(known.entries[1].size, 6u);
    EXPECT_STREQ(known.entries[1].name, "/tmp/d/b.txt");
    EXPECT_STREQ(known.entries[2].hash[HASH_SHA1], "a9993e364706816aba3e25717850c26c9cd0d89d");
    EXPECT_STREQ(known.entries[2].name, "star.txt");
    // A hash that is all digits is a hash, not a size.
    EXPECT_STREQ(known.entries[3].hash[HASH_XXH64], "1234567890123456");
    EXPECT_EQ(known.entries[3].size, KNOWN_NO_SIZE);
    EXPECT_EQ(known.set, (1u << HASH_MD5) | (1u << HASH_SHA1) | (1u << HASH_XXH64));
    known_free(&known);
}

TEST(HashdeepKnown, RefusesTextInNeitherFormat)
{
    known_set   known;
    std::string text = "this is not a known file\n";

    known_init(&known);
    EXPECT_EQ(known_add_text(&known, text.data(), text.size()), -1);
    known_free(&known);
}

TEST(HashdeepKnown, FindsMatchesPartialMatchesAndPrefersTheSameName)
{
    known_set    known;
    std::string  text = "%%%% HASHDEEP-1.0\n%%%% size,md5,sha1,filename\n"
                        "3,900150983cd24fb0d6963f7d28e17f72,a9993e364706816aba3e25717850c26c9cd0d89d,OLD\\ABC.TXT\n"
                        "3,900150983cd24fb0d6963f7d28e17f72,a9993e364706816aba3e25717850c26c9cd0d89d,new/abc.txt\n";
    char         hashes[HASH_COUNT][HASH_TEXT];
    known_entry *entry;

    known_init(&known);
    ASSERT_EQ(known_add_text(&known, text.data(), text.size()), 2);
    hash_all("abc", hashes);

    EXPECT_EQ(known_find(&known, hashes, 3, "NEW\\ABC.TXT", &entry), KNOWN_MATCH);
    EXPECT_EQ(entry, &known.entries[1]);
    EXPECT_EQ(known_find(&known, hashes, 3, "elsewhere.txt", &entry), KNOWN_MATCH);
    // Another size makes it a partial match, as another hash of the two would.
    EXPECT_EQ(known_find(&known, hashes, 4, "new/abc.txt", &entry), KNOWN_PARTIAL);

    char other[HASH_COUNT][HASH_TEXT];

    memcpy(other, hashes, sizeof(other));
    other[HASH_SHA1][0] = '0';
    EXPECT_EQ(known_find(&known, other, 3, "new/abc.txt", &entry), KNOWN_PARTIAL);

    hash_all("abd", other);
    EXPECT_EQ(known_find(&known, other, 3, "new/abc.txt", &entry), KNOWN_NONE);
    EXPECT_EQ(entry, nullptr);
    known_free(&known);
}

TEST(HashdeepKnown, ComparesNamesAsDosDoes)
{
    EXPECT_TRUE(known_same_name("d/sub/c.txt", "D\\SUB\\C.TXT"));
    EXPECT_FALSE(known_same_name("d/sub/c.txt", "d/sub/c.txt2"));
}