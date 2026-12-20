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
 * @file pipe_tests.cpp
 * @brief Tests of libdos64's pipes between a program's threads (D253), with the host's threads.
 */

#include <cstdint>
#include <cstring>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include <dos64/pipe.h>

namespace
{

std::vector<uint8_t> pattern(size_t size, unsigned seed)
{
    std::vector<uint8_t> data(size);

    for(size_t i = 0; i < size; i++) data[i] = (uint8_t)((i * 31 + seed) % 253);

    return data;
}

}  // namespace

TEST(Pipe, BytesComeOutInOrderAndTheEndIsToldOnce)
{
    dos64_pipe *p = dos64_pipe_open(16);
    char        out[32];

    ASSERT_NE(p, nullptr);
    EXPECT_EQ(dos64_pipe_room(p), 16u);
    EXPECT_EQ(dos64_pipe_write(p, "hello, ", 7), 7);
    EXPECT_EQ(dos64_pipe_write(p, "pipe", 4), 4);
    EXPECT_EQ(dos64_pipe_waiting(p), 11u);
    EXPECT_EQ(dos64_pipe_room(p), 5u);

    // A read takes what waits, not all it was asked for; the ring goes round its end.
    EXPECT_EQ(dos64_pipe_read(p, out, 5), 5);
    EXPECT_EQ(dos64_pipe_write(p, "0123456789", 10), 10);
    EXPECT_EQ(dos64_pipe_read(p, out + 5, sizeof(out) - 5), 16);
    EXPECT_EQ(std::string(out, 21), "hello, pipe0123456789");

    EXPECT_FALSE(dos64_pipe_ended(p));
    dos64_pipe_close_write(p);
    EXPECT_TRUE(dos64_pipe_ended(p));
    EXPECT_EQ(dos64_pipe_read(p, out, sizeof(out)), 0);
    EXPECT_EQ(dos64_pipe_read(p, out, sizeof(out)), 0);
    dos64_pipe_close_read(p);
}

TEST(Pipe, WhatWaitsIsReadAfterTheWriterClosed)
{
    dos64_pipe *p = dos64_pipe_open(0);
    char        out[8];

    ASSERT_NE(p, nullptr);
    EXPECT_EQ(dos64_pipe_room(p), 64u * 1024);
    EXPECT_EQ(dos64_pipe_write(p, "last", 4), 4);
    dos64_pipe_close_write(p);
    EXPECT_FALSE(dos64_pipe_ended(p));
    EXPECT_EQ(dos64_pipe_read_all(p, out, 8), 4) << "fewer than asked only at the end";
    EXPECT_EQ(std::string(out, 4), "last");
    EXPECT_TRUE(dos64_pipe_ended(p));
    dos64_pipe_close_read(p);
}

TEST(Pipe, AWriteToAClosedReaderTakesNothingMore)
{
    dos64_pipe *p = dos64_pipe_open(8);

    ASSERT_NE(p, nullptr);
    EXPECT_EQ(dos64_pipe_write(p, "abcd", 4), 4);
    dos64_pipe_close_read(p);
    EXPECT_EQ(dos64_pipe_room(p), 0u);
    EXPECT_EQ(dos64_pipe_write(p, "efgh", 4), 0);
    dos64_pipe_close_write(p);
}

TEST(Pipe, TwoRolesTalkThroughAPipeEachWay)
{
    // A megabyte goes through a pipe far smaller than it, in pieces of odd sizes, and its sum comes back through
    // another: each side waits for the other again and again.
    dos64_pipe          *there = dos64_pipe_open(4096), *back = dos64_pipe_open(64);
    std::vector<uint8_t> data = pattern(1024 * 1024 + 7, 5), got;
    uint64_t             sum = 0, answer = 0;

    ASSERT_NE(there, nullptr);
    ASSERT_NE(back, nullptr);

    std::thread receiver(
        [&]
        {
            uint8_t  piece[3001];
            uint64_t total = 0;
            int64_t  n;

            while((n = dos64_pipe_read(there, piece, sizeof(piece))) > 0)
            {
                got.insert(got.end(), piece, piece + n);

                for(int64_t i = 0; i < n; i++) total += piece[i];
            }

            dos64_pipe_close_read(there);
            dos64_pipe_write(back, &total, sizeof(total));
            dos64_pipe_close_write(back);
        });

    for(size_t at = 0; at < data.size();)
    {
        size_t piece = std::min<size_t>(data.size() - at, 1 + at % 7919);

        ASSERT_EQ(dos64_pipe_write(there, &data[at], piece), (int64_t)piece);
        at += piece;
    }

    dos64_pipe_close_write(there);

    for(uint8_t byte : data) sum += byte;

    EXPECT_EQ(dos64_pipe_read_all(back, &answer, sizeof(answer)), (int64_t)sizeof(answer));
    EXPECT_EQ(dos64_pipe_read(back, &answer + 1, 0), 0);
    receiver.join();
    dos64_pipe_close_read(back);

    EXPECT_EQ(answer, sum);
    EXPECT_EQ(got, data);
}

TEST(Pipe, AWriterThatWaitsForRoomIsToldWhenTheReaderGoes)
{
    dos64_pipe *p       = dos64_pipe_open(4);
    int64_t     written = -1;

    ASSERT_NE(p, nullptr);

    std::thread writer([&] { written = dos64_pipe_write(p, "0123456789", 10); });

    // The writer fills the pipe and waits; then the reader goes without reading.
    while(dos64_pipe_waiting(p) < 4) std::this_thread::yield();

    dos64_pipe_close_read(p);
    writer.join();
    EXPECT_EQ(written, 4);
    dos64_pipe_close_write(p);
}