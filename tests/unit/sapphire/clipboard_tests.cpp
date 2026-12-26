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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file clipboard_tests.cpp
 * @brief Unit tests for the host's clipboard store (D402): clipboard.c's offer, enumeration and get.
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "clipboard.h"

namespace
{

class ClipboardTest : public ::testing::Test
{
protected:
    clipboard c;

    void SetUp() override { std::memset(&c, 0, sizeof(c)); }
    void TearDown() override { clipboard_clear(&c); }
};

TEST_F(ClipboardTest, OfferCountsAndNamesInOrder)
{
    const char *text = "hello";
    const char *html = "<b>hello</b>";

    EXPECT_TRUE(clipboard_offer(&c, "text/plain", text, 5));
    EXPECT_TRUE(clipboard_offer(&c, "text/html", html, 12));

    EXPECT_EQ(clipboard_count(&c), 2);
    EXPECT_STREQ(clipboard_name(&c, 0), "text/plain");
    EXPECT_STREQ(clipboard_name(&c, 1), "text/html");
    EXPECT_EQ(clipboard_name(&c, 2), nullptr);
    EXPECT_EQ(clipboard_name(&c, -1), nullptr);
}

TEST_F(ClipboardTest, OfferCopiesTheData)
{
    char text[] = "hello";

    ASSERT_TRUE(clipboard_offer(&c, "text/plain", text, 5));

    text[0] = 'J'; /* the store keeps its own copy */

    char buffer[8] = {0};

    EXPECT_EQ(clipboard_get(&c, "text/plain", buffer, sizeof(buffer)), 5u);
    EXPECT_STREQ(buffer, "hello");
}

TEST_F(ClipboardTest, OfferReplacesAFormatOfTheSameName)
{
    ASSERT_TRUE(clipboard_offer(&c, "text/plain", "first", 5));
    ASSERT_TRUE(clipboard_offer(&c, "text/plain", "second", 6));

    EXPECT_EQ(clipboard_count(&c), 1);

    char buffer[8] = {0};

    EXPECT_EQ(clipboard_get(&c, "text/plain", buffer, sizeof(buffer)), 6u);
    EXPECT_STREQ(buffer, "second");
}

TEST_F(ClipboardTest, NamesMatchWithoutCase)
{
    ASSERT_TRUE(clipboard_offer(&c, "Text/Plain", "hello", 5));

    char buffer[8] = {0};

    EXPECT_EQ(clipboard_get(&c, "text/plain", buffer, sizeof(buffer)), 5u);
    EXPECT_EQ(clipboard_get(&c, "TEXT/PLAIN", buffer, sizeof(buffer)), 5u);
    EXPECT_STREQ(buffer, "hello");
}

TEST_F(ClipboardTest, GetSizesTheBufferAndCopiesWhatFits)
{
    const char *text = "hello world";

    ASSERT_TRUE(clipboard_offer(&c, "text/plain", text, 11));

    /* A first call with no buffer gives the full size. */
    EXPECT_EQ(clipboard_get(&c, "text/plain", nullptr, 0), 11u);

    /* A small buffer gets what fits, and the return is still the full size. */
    char buffer[5] = {0};

    EXPECT_EQ(clipboard_get(&c, "text/plain", buffer, sizeof(buffer)), 11u);
    EXPECT_EQ(std::memcmp(buffer, "hello", 5), 0);
}

TEST_F(ClipboardTest, GetUnknownFormatReturnsZero)
{
    ASSERT_TRUE(clipboard_offer(&c, "text/plain", "hello", 5));

    char buffer[8];

    EXPECT_EQ(clipboard_get(&c, "text/html", buffer, sizeof(buffer)), 0u);
    EXPECT_EQ(clipboard_get(&c, nullptr, buffer, sizeof(buffer)), 0u);
}

TEST_F(ClipboardTest, TheNinthFormatIsRefused)
{
    const char *data = "x";
    char        name[16];

    for(int i = 0; i < CLIPBOARD_MAX_FORMATS; i++)
    {
        std::snprintf(name, sizeof(name), "text/f%d", i);
        ASSERT_TRUE(clipboard_offer(&c, name, data, 1)) << i;
    }

    EXPECT_EQ(clipboard_count(&c), CLIPBOARD_MAX_FORMATS);
    EXPECT_FALSE(clipboard_offer(&c, "text/ninth", data, 1));
    EXPECT_EQ(clipboard_count(&c), CLIPBOARD_MAX_FORMATS);
}

TEST_F(ClipboardTest, OversizeAndZeroSizeAreRefused)
{
    std::vector<uint8_t> big(CLIPBOARD_MAX_SIZE + 1, 0x41);
    std::vector<uint8_t> exact(CLIPBOARD_MAX_SIZE, 0x42);

    EXPECT_FALSE(clipboard_offer(&c, "text/plain", big.data(), big.size()));
    EXPECT_TRUE(clipboard_offer(&c, "text/plain", exact.data(), exact.size()));
    EXPECT_EQ(clipboard_get(&c, "text/plain", nullptr, 0), (size_t)CLIPBOARD_MAX_SIZE);

    clipboard_clear(&c);

    EXPECT_FALSE(clipboard_offer(&c, "text/plain", "x", 0));
    EXPECT_FALSE(clipboard_offer(&c, "text/plain", nullptr, 4));
}

TEST_F(ClipboardTest, BadNamesAreRefused)
{
    const char *data = "x";
    char        long_name[CLIPBOARD_NAME_MAX + 8];

    std::memset(long_name, 'a', sizeof(long_name) - 1);
    long_name[sizeof(long_name) - 1] = 0;

    EXPECT_FALSE(clipboard_offer(&c, "", data, 1));
    EXPECT_FALSE(clipboard_offer(&c, nullptr, data, 1));
    EXPECT_FALSE(clipboard_offer(&c, long_name, data, 1));
    EXPECT_FALSE(clipboard_offer(&c, " text/plain", data, 1));
    EXPECT_FALSE(clipboard_offer(&c, "text/plain ", data, 1));
    EXPECT_FALSE(clipboard_offer(&c, "text/\x01" "plain", data, 1));
    EXPECT_EQ(clipboard_count(&c), 0);
}

TEST_F(ClipboardTest, ClearEmptiesTheStore)
{
    ASSERT_TRUE(clipboard_offer(&c, "text/plain", "hello", 5));
    ASSERT_TRUE(clipboard_offer(&c, "text/html", "<b>hi</b>", 8));

    clipboard_clear(&c);

    EXPECT_EQ(clipboard_count(&c), 0);
    EXPECT_EQ(clipboard_name(&c, 0), nullptr);

    char buffer[8];

    EXPECT_EQ(clipboard_get(&c, "text/plain", buffer, sizeof(buffer)), 0u);

    /* The store is usable again after a clear. */
    EXPECT_TRUE(clipboard_offer(&c, "text/plain", "again", 5));
    EXPECT_EQ(clipboard_count(&c), 1);
}

TEST_F(ClipboardTest, NullStoreIsSafe)
{
    EXPECT_EQ(clipboard_count(nullptr), 0);
    EXPECT_EQ(clipboard_name(nullptr, 0), nullptr);
    EXPECT_EQ(clipboard_get(nullptr, "text/plain", nullptr, 0), 0u);
    EXPECT_FALSE(clipboard_offer(nullptr, "text/plain", "x", 1));

    clipboard_clear(nullptr); /* must not crash */
}

} /* namespace */
