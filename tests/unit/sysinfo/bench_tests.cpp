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
 * @file bench_tests.cpp
 * @brief Unit tests for SYSINFO's processor benchmark: its work is right, and a short run measures everything.
 */

#include <chrono>
#include <cstring>

#include <gtest/gtest.h>

#include "bench.h"

namespace
{

uint64_t host_clock()
{
    return (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

}  // namespace

TEST(SysinfoBench, TheWorkIsRight)
{
    EXPECT_EQ(bench_sieve(), 1028u) << "the primes below 8192";
    EXPECT_EQ(bench_crc32((const uint8_t *)"123456789", 9), 0xCBF43926u) << "CRC-32's check value";

    double a[4] = {1, 2, 3, 4}, b[4] = {5, 6, 7, 8}, c[4];

    bench_matrix(a, b, c, 2);
    EXPECT_DOUBLE_EQ(c[0], 19);
    EXPECT_DOUBLE_EQ(c[1], 22);
    EXPECT_DOUBLE_EQ(c[2], 43);
    EXPECT_DOUBLE_EQ(c[3], 50);
}

TEST(SysinfoBench, AShortRunMeasuresEverything)
{
    bench_results r;

    ASSERT_TRUE(bench_run(host_clock, 20, 4u << 20, &r));
    EXPECT_GT(r.sieves, 0);
    EXPECT_GT(r.crc_mb, 0);
    EXPECT_GT(r.mflops, 0);
    EXPECT_GT(r.read_mb, 0);
    EXPECT_GT(r.write_mb, 0);
    EXPECT_GT(r.copy_mb, 0);
    EXPECT_GT(r.latency_ns[0], 0) << "4 KB";
    EXPECT_GT(r.latency_ns[10], 0) << "4 MB";
    EXPECT_EQ(r.latency_ns[11], 0) << "8 MB does not fit the buffer";
    EXPECT_EQ(r.latency_size[14], 64u << 20);
}