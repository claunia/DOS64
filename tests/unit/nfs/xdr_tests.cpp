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
 * @file xdr_tests.cpp
 * @brief Tests of NFS.IFS's XDR writer and reader (RFC 4506).
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "xdr.h"

namespace
{
std::vector<uint8_t> Written(const xdr_writer &w) { return std::vector<uint8_t>(w.data, w.data + w.at); }
}  // namespace

TEST(Xdr, IntegersAreBigEndian)
{
    uint8_t    buffer[32];
    xdr_writer w;

    xdr_writer_init(&w, buffer, sizeof(buffer));
    xdr_put_u32(&w, 0x01020304);
    xdr_put_i32(&w, -2);
    xdr_put_u64(&w, 0x1122334455667788ull);
    xdr_put_bool(&w, true);
    xdr_put_bool(&w, false);

    ASSERT_FALSE(w.failed);
    EXPECT_EQ(Written(w), (std::vector<uint8_t>{1,    2,    3,    4,    0xFF, 0xFF, 0xFF, 0xFE, 0x11, 0x22, 0x33, 0x44,
                                                0x55, 0x66, 0x77, 0x88, 0,    0,    0,    1,    0,    0,    0,    0}));

    xdr_reader r;

    xdr_reader_init(&r, buffer, w.at);
    EXPECT_EQ(xdr_get_u32(&r), 0x01020304u);
    EXPECT_EQ(xdr_get_i32(&r), -2);
    EXPECT_EQ(xdr_get_u64(&r), 0x1122334455667788ull);
    EXPECT_TRUE(xdr_get_bool(&r));
    EXPECT_FALSE(xdr_get_bool(&r));
    EXPECT_FALSE(r.failed);
    EXPECT_EQ(r.at, r.size);
}

TEST(Xdr, OpaqueAndStringsArePaddedWithZeros)
{
    uint8_t    buffer[64];
    xdr_writer w;

    std::memset(buffer, 0xAA, sizeof(buffer));
    xdr_writer_init(&w, buffer, sizeof(buffer));
    xdr_put_string(&w, "tcp");
    xdr_put_opaque(&w, "abcde", 5);
    xdr_put_fixed(&w, "xy", 2);
    xdr_put_string(&w, "");

    ASSERT_FALSE(w.failed);
    EXPECT_EQ(Written(w), (std::vector<uint8_t>{0,   0,   0,   3, 't', 'c', 'p', 0,   0, 0, 0, 5, 'a', 'b',
                                                'c', 'd', 'e', 0, 0,   0,   'x', 'y', 0, 0, 0, 0, 0,   0}));

    xdr_reader r;
    char       text[8];
    size_t     length;

    xdr_reader_init(&r, buffer, w.at);
    xdr_get_string(&r, text, sizeof(text));
    EXPECT_STREQ(text, "tcp");

    const uint8_t *opaque = xdr_get_opaque(&r, 16, &length);

    ASSERT_NE(opaque, nullptr);
    EXPECT_EQ(length, 5u);
    EXPECT_EQ(std::memcmp(opaque, "abcde", 5), 0);

    uint8_t fixed[2];

    xdr_get_fixed(&r, fixed, 2);
    EXPECT_EQ(std::memcmp(fixed, "xy", 2), 0);
    xdr_get_string(&r, text, sizeof(text));
    EXPECT_STREQ(text, "");
    EXPECT_FALSE(r.failed);
    EXPECT_EQ(r.at, r.size);
}

TEST(Xdr, PutSpaceGivesRoomPadded)
{
    uint8_t    buffer[8];
    xdr_writer w;

    std::memset(buffer, 0xAA, sizeof(buffer));
    xdr_writer_init(&w, buffer, sizeof(buffer));

    uint8_t *p = xdr_put_space(&w, 3);

    ASSERT_EQ(p, buffer);
    EXPECT_EQ(buffer[3], 0);
    EXPECT_EQ(w.at, 4u);
    EXPECT_EQ(xdr_padded(0), 0u);
    EXPECT_EQ(xdr_padded(1), 4u);
    EXPECT_EQ(xdr_padded(4), 4u);
    EXPECT_EQ(xdr_padded(5), 8u);
}

TEST(Xdr, WriterFailsWhenFullAndStaysFailed)
{
    uint8_t    buffer[8];
    xdr_writer w;

    xdr_writer_init(&w, buffer, sizeof(buffer));
    xdr_put_u32(&w, 1);
    xdr_put_string(&w, "abcde");  // 12 bytes, 4 left: its length fits, its bytes do not.
    EXPECT_TRUE(w.failed);
    EXPECT_EQ(w.at, 8u);

    // Nothing more is written, even what would fit.
    xdr_writer_init(&w, buffer, sizeof(buffer));
    xdr_put_space(&w, 12);
    EXPECT_TRUE(w.failed);
    xdr_put_u32(&w, 2);
    EXPECT_EQ(w.at, 0u);
    EXPECT_EQ(xdr_put_space(&w, 0), nullptr);
}

TEST(Xdr, ReaderFailsOnMissingData)
{
    const uint8_t data[] = {0, 0, 0, 1, 0, 0};
    xdr_reader    r;

    xdr_reader_init(&r, data, sizeof(data));
    EXPECT_EQ(xdr_get_u32(&r), 1u);
    EXPECT_EQ(xdr_get_u32(&r), 0u);
    EXPECT_TRUE(r.failed);
    EXPECT_EQ(r.at, 4u);
}

TEST(Xdr, ReaderFailsOnOpaqueLongerThanAllowedOrThanTheData)
{
    const uint8_t data[] = {0, 0, 0, 5, 'a', 'b', 'c', 'd', 'e', 0, 0, 0};
    xdr_reader    r;
    size_t        length = 99;

    xdr_reader_init(&r, data, sizeof(data));
    EXPECT_EQ(xdr_get_opaque(&r, 4, &length), nullptr);
    EXPECT_EQ(length, 0u);
    EXPECT_TRUE(r.failed);

    // The padding is part of the item: without it, the data is short.
    xdr_reader_init(&r, data, 9);
    EXPECT_EQ(xdr_get_opaque(&r, 8, &length), nullptr);
    EXPECT_TRUE(r.failed);

    // A length near 4 GiB does not wrap.
    const uint8_t huge[] = {0xFF, 0xFF, 0xFF, 0xFE, 0, 0, 0, 0};

    xdr_reader_init(&r, huge, sizeof(huge));
    EXPECT_EQ(xdr_get_opaque(&r, SIZE_MAX, &length), nullptr);
    EXPECT_TRUE(r.failed);
}

TEST(Xdr, ReaderRefusesStringsTooLongOrWithNul)
{
    const uint8_t long_text[] = {0, 0, 0, 4, 'a', 'b', 'c', 'd'};
    const uint8_t with_nul[]  = {0, 0, 0, 3, 'a', 0, 'c', 0};
    xdr_reader    r;
    char          text[4] = "zz";

    xdr_reader_init(&r, long_text, sizeof(long_text));
    xdr_get_string(&r, text, sizeof(text));
    EXPECT_TRUE(r.failed);
    EXPECT_STREQ(text, "");

    std::strcpy(text, "zz");
    xdr_reader_init(&r, with_nul, sizeof(with_nul));
    xdr_get_string(&r, text, sizeof(text));
    EXPECT_TRUE(r.failed);
    EXPECT_STREQ(text, "");
}

TEST(Xdr, BooleansAreZeroOrOne)
{
    const uint8_t data[] = {0, 0, 0, 2};
    xdr_reader    r;

    xdr_reader_init(&r, data, sizeof(data));
    EXPECT_FALSE(xdr_get_bool(&r));
    EXPECT_TRUE(r.failed);
}

TEST(Xdr, SkipPassesOverPadding)
{
    const uint8_t data[] = {1, 2, 3, 0, 0, 0, 0, 7};
    xdr_reader    r;

    xdr_reader_init(&r, data, sizeof(data));
    xdr_skip(&r, 3);
    EXPECT_EQ(xdr_get_u32(&r), 7u);
    EXPECT_FALSE(r.failed);
}