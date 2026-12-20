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
 * @file sntp_tests.cpp
 * @brief Tests of NTP's SNTP messages (RFC 4330).
 */

#include <cstring>

#include <gtest/gtest.h>

#include "sntp.h"

namespace
{

constexpr int64_t kSecond = 1000000;

// 2030-06-15 12:00:00 UTC, which is 1907755200 seconds after 1970.
constexpr int64_t kNoon2030 = 1907755200LL * kSecond;

void put64(uint8_t *p, uint64_t v)
{
    for(int i = 7; i >= 0; i--, v >>= 8) p[i] = (uint8_t)v;
}

/** A server's answer to a request that sent @p transmit, received at @p t2 and sent at @p t3. */
std::vector<uint8_t> Answer(uint64_t transmit, int64_t t2, int64_t t3, uint8_t stratum = 2, uint8_t first = 0x24)
{
    std::vector<uint8_t> m(SNTP_MESSAGE, 0);

    m[0] = first;  // No warning, version 4, server.
    m[1] = stratum;
    put64(&m[24], transmit);
    put64(&m[32], sntp_from_unix(t2));
    put64(&m[40], sntp_from_unix(t3));
    return m;
}

}  // namespace

TEST(Sntp, TimestampsGoBothWays)
{
    EXPECT_EQ(sntp_to_unix(2208988800ull << 32), 0) << "1970";
    EXPECT_EQ(sntp_from_unix(0), 2208988800ull << 32);
    EXPECT_EQ(sntp_to_unix(sntp_from_unix(kNoon2030 + 123456)), kNoon2030 + 123456);
    EXPECT_EQ(sntp_to_unix(0x80000000ull << 32 | 0x80000000ull), (0x80000000ll - 2208988800ll) * kSecond + 500000);

    // After 2036-02-07 the seconds start again from 0: their top bit clear is the next era (RFC 4330 3).
    int64_t in_2040 = 2208988800ll * kSecond;  // 2040-01-01... as seconds since 1970, past the era's end.

    EXPECT_EQ(sntp_to_unix(sntp_from_unix(in_2040)), in_2040);
    EXPECT_LT(sntp_from_unix(in_2040) >> 32, 0x80000000ull);
}

TEST(Sntp, ARequestIsAVersion4ClientWithItsTimestamp)
{
    uint8_t m[SNTP_MESSAGE];

    memset(m, 0xAA, sizeof(m));
    sntp_request(m, 0x0123456789ABCDEFull);
    EXPECT_EQ(m[0], 0x23);

    for(int i = 1; i < 40; i++) EXPECT_EQ(m[i], 0) << i;

    EXPECT_EQ(m[40], 0x01);
    EXPECT_EQ(m[47], 0xEF);
}

TEST(Sntp, TheAnswerGivesTheTimeAtArrival)
{
    // Sent at local 10 s, back at 10.100 s; the server held it 20 ms: 80 ms of round trip, 40 ms each way.
    uint64_t    transmit = 0x1122334455667788ull;
    auto        m        = Answer(transmit, kNoon2030, kNoon2030 + 20000);
    sntp_result r;

    ASSERT_EQ(sntp_answer(m.data(), m.size(), transmit, 10 * kSecond, 10 * kSecond + 100000, &r), SNTP_OK);
    EXPECT_EQ(r.delay_us, 80000);
    EXPECT_EQ(r.server_us, kNoon2030 + 20000 + 40000);
    EXPECT_EQ(r.stratum, 2);
}

TEST(Sntp, AnswersThatCannotBeTrustedAreRefused)
{
    uint64_t    transmit = 42;
    sntp_result r;
    auto        good = Answer(transmit, kNoon2030, kNoon2030);

    EXPECT_EQ(sntp_answer(good.data(), 47, transmit, 0, 1, &r), SNTP_SHORT);
    EXPECT_EQ(sntp_answer(good.data(), good.size(), 43, 0, 1, &r), SNTP_NOT_OURS);

    auto client = Answer(transmit, kNoon2030, kNoon2030, 2, 0x23);
    EXPECT_EQ(sntp_answer(client.data(), client.size(), transmit, 0, 1, &r), SNTP_NOT_SERVER);

    auto version2 = Answer(transmit, kNoon2030, kNoon2030, 2, 0x14);
    EXPECT_EQ(sntp_answer(version2.data(), version2.size(), transmit, 0, 1, &r), SNTP_NOT_SERVER);

    auto version3 = Answer(transmit, kNoon2030, kNoon2030, 2, 0x1C);
    EXPECT_EQ(sntp_answer(version3.data(), version3.size(), transmit, 0, 1, &r), SNTP_OK) << "NTPv3 servers";

    auto unset = Answer(transmit, kNoon2030, kNoon2030, 2, 0xE4);
    EXPECT_EQ(sntp_answer(unset.data(), unset.size(), transmit, 0, 1, &r), SNTP_UNSYNCHRONIZED);

    auto far = Answer(transmit, kNoon2030, kNoon2030, 16);
    EXPECT_EQ(sntp_answer(far.data(), far.size(), transmit, 0, 1, &r), SNTP_UNSYNCHRONIZED);

    auto no_time = Answer(transmit, kNoon2030, kNoon2030);
    memset(&no_time[40], 0, 8);
    EXPECT_EQ(sntp_answer(no_time.data(), no_time.size(), transmit, 0, 1, &r), SNTP_NO_TIME);

    auto kiss = Answer(transmit, kNoon2030, kNoon2030, 0);
    memcpy(&kiss[12], "RATE", 4);
    EXPECT_EQ(sntp_answer(kiss.data(), kiss.size(), transmit, 0, 1, &r), SNTP_KISS);
    EXPECT_STREQ(r.kiss, "RATE");
}