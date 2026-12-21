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
 * @file reorder_tests.cpp
 * @brief Unit tests of the 802.11 layer's receive window of a Block Ack session (net/wifi/reorder.c, D309): frames in
 * order, out of order, duplicates, the window's moves, Block Ack Requests, frames given up, and sequence numbers
 * past 4095.
 */

#include <gtest/gtest.h>

#include <memory>
#include <vector>

#include "wifi_test.h"

namespace
{

/** A window, its pool, and the sequence numbers released, each frame carrying its own in two bytes. */
struct Window
{
    wifi_reorder                       reorder;
    std::unique_ptr<wifi_reorder_pool> pool = std::make_unique<wifi_reorder_pool>();
    std::vector<unsigned>              out;

    Window(uint16_t start, unsigned size)
    {
        pool->used = 0;
        wifi_reorder_start(&reorder, start, size);
    }

    static void release(void *context, uint8_t *frame, size_t length)
    {
        EXPECT_EQ(length, 2u);
        static_cast<Window *>(context)->out.push_back(unsigned(frame[0] | frame[1] << 8));
    }

    unsigned in(unsigned sequence, uint64_t now = 0)
    {
        uint8_t frame[2] = {uint8_t(sequence), uint8_t(sequence >> 8)};

        return wifi_reorder_input(&reorder, pool.get(), uint16_t(sequence), frame, sizeof(frame), now, release, this);
    }

    unsigned move(unsigned start) { return wifi_reorder_move(&reorder, pool.get(), uint16_t(start), 0, release, this); }

    unsigned expire(uint64_t now)
    { return wifi_reorder_expire(&reorder, pool.get(), now, WIFI_BA_HOLE_MS, release, this); }
};

using list = std::vector<unsigned>;

TEST(WifiReorder, FramesInOrderAreReleasedAsTheyCome)
{
    Window w(100, 64);

    for(unsigned n = 100; n < 110; n++) EXPECT_EQ(w.in(n), unsigned(WIFI_REORDER_RELEASED));

    EXPECT_EQ(w.out, (list{100, 101, 102, 103, 104, 105, 106, 107, 108, 109}));
    EXPECT_EQ(w.reorder.start, 110);
    EXPECT_EQ(w.reorder.held, 0);
    EXPECT_EQ(w.pool->used, 0u);
}

TEST(WifiReorder, FramesOutOfOrderWaitForTheOneMissing)
{
    Window w(100, 64);

    EXPECT_EQ(w.in(100), unsigned(WIFI_REORDER_RELEASED));
    EXPECT_EQ(w.in(102), unsigned(WIFI_REORDER_HELD));
    EXPECT_EQ(w.in(104), unsigned(WIFI_REORDER_HELD));
    EXPECT_EQ(w.in(103), unsigned(WIFI_REORDER_HELD));
    EXPECT_EQ(w.out, (list{100}));
    EXPECT_EQ(w.reorder.held, 3);

    // The one missing: everything after it in order follows.
    EXPECT_EQ(w.in(101), unsigned(WIFI_REORDER_RELEASED));
    EXPECT_EQ(w.out, (list{100, 101, 102, 103, 104}));
    EXPECT_EQ(w.reorder.start, 105);
    EXPECT_EQ(w.reorder.held, 0);
    EXPECT_EQ(w.pool->used, 0u);
}

TEST(WifiReorder, DuplicatesAreDropped)
{
    Window w(10, 64);

    EXPECT_EQ(w.in(10), unsigned(WIFI_REORDER_RELEASED));
    EXPECT_EQ(w.in(12), unsigned(WIFI_REORDER_HELD));

    // One held already, and one released already.
    EXPECT_EQ(w.in(12), unsigned(WIFI_REORDER_DUPLICATE));
    EXPECT_EQ(w.in(10), unsigned(WIFI_REORDER_OLD));
    EXPECT_EQ(w.in(9), unsigned(WIFI_REORDER_OLD));
    EXPECT_EQ(w.reorder.held, 1);

    EXPECT_EQ(w.in(11), unsigned(WIFI_REORDER_RELEASED));
    EXPECT_EQ(w.in(11), unsigned(WIFI_REORDER_OLD));
    EXPECT_EQ(w.in(12), unsigned(WIFI_REORDER_OLD));
    EXPECT_EQ(w.out, (list{10, 11, 12}));
}

TEST(WifiReorder, AFramePastTheWindowMovesIt)
{
    Window w(0, 8);

    // 0 is missing; 1, 3 and 7 are held: the window is 0 to 7.
    EXPECT_EQ(w.in(1), unsigned(WIFI_REORDER_HELD));
    EXPECT_EQ(w.in(3), unsigned(WIFI_REORDER_HELD));
    EXPECT_EQ(w.in(7), unsigned(WIFI_REORDER_HELD));
    EXPECT_TRUE(w.out.empty());

    // 10 makes the window 3 to 10: 1 is released, 0 and 2 given up, then 3, in order from the new start.
    EXPECT_EQ(w.in(10), unsigned(WIFI_REORDER_HELD));
    EXPECT_EQ(w.out, (list{1, 3}));
    EXPECT_EQ(w.reorder.start, 4);
    EXPECT_EQ(w.reorder.held, 2);

    // One far past it empties the window, in order, and is its last frame.
    EXPECT_EQ(w.in(500), unsigned(WIFI_REORDER_HELD));
    EXPECT_EQ(w.out, (list{1, 3, 7, 10}));
    EXPECT_EQ(w.reorder.start, 493);
    EXPECT_EQ(w.reorder.held, 1);

    // What the window left behind is old.
    EXPECT_EQ(w.in(2), unsigned(WIFI_REORDER_OLD));
    EXPECT_EQ(w.in(492), unsigned(WIFI_REORDER_OLD));
}

TEST(WifiReorder, AWindowOfOneFrameHoldsNothing)
{
    Window w(5, 1);

    EXPECT_EQ(w.in(7), unsigned(WIFI_REORDER_RELEASED));
    EXPECT_EQ(w.in(6), unsigned(WIFI_REORDER_OLD));
    EXPECT_EQ(w.in(8), unsigned(WIFI_REORDER_RELEASED));
    EXPECT_EQ(w.out, (list{7, 8}));
    EXPECT_EQ(w.pool->used, 0u);
}

TEST(WifiReorder, ABlockAckRequestMovesTheWindow)
{
    Window w(20, 64);

    EXPECT_EQ(w.in(22), unsigned(WIFI_REORDER_HELD));
    EXPECT_EQ(w.in(25), unsigned(WIFI_REORDER_HELD));
    EXPECT_EQ(w.in(26), unsigned(WIFI_REORDER_HELD));

    // To 24: 22 is released, 20, 21 and 23 are given up; 24 is waited for.
    EXPECT_EQ(w.move(24), 3u);
    EXPECT_EQ(w.out, (list{22}));
    EXPECT_EQ(w.reorder.start, 24);

    // To 25: 24 is given up, and 25 and 26 follow in order.
    EXPECT_EQ(w.move(25), 1u);
    EXPECT_EQ(w.out, (list{22, 25, 26}));
    EXPECT_EQ(w.reorder.start, 27);

    // One that is not ahead changes nothing; one far ahead, with nothing held, only moves the start.
    EXPECT_EQ(w.move(27), 0u);
    EXPECT_EQ(w.move(10), 0u);
    EXPECT_EQ(w.reorder.start, 27);
    EXPECT_EQ(w.move(1000), 973u);
    EXPECT_EQ(w.reorder.start, 1000);
    EXPECT_EQ(w.in(1000), unsigned(WIFI_REORDER_RELEASED));
}

TEST(WifiReorder, AFrameMissingIsGivenUpAfterAWhile)
{
    Window w(0, 64);

    EXPECT_EQ(w.in(0, 1000), unsigned(WIFI_REORDER_RELEASED));

    // Nothing held: nothing to give up, however long.
    EXPECT_EQ(w.expire(5000), 0u);

    EXPECT_EQ(w.in(2, 5000), unsigned(WIFI_REORDER_HELD));
    EXPECT_EQ(w.in(3, 5010), unsigned(WIFI_REORDER_HELD));
    EXPECT_EQ(w.in(6, 5020), unsigned(WIFI_REORDER_HELD));
    EXPECT_EQ(w.expire(5000 + WIFI_BA_HOLE_MS - 1), 0u);
    EXPECT_EQ(w.out, (list{0}));

    // 1 is given up: 2 and 3 go, and 4 is waited for from then.
    EXPECT_EQ(w.expire(5000 + WIFI_BA_HOLE_MS), 1u);
    EXPECT_EQ(w.out, (list{0, 2, 3}));
    EXPECT_EQ(w.reorder.start, 4);
    EXPECT_EQ(w.expire(5000 + 2 * WIFI_BA_HOLE_MS - 1), 0u);
    EXPECT_EQ(w.expire(5000 + 2 * WIFI_BA_HOLE_MS), 2u);
    EXPECT_EQ(w.out, (list{0, 2, 3, 6}));
    EXPECT_EQ(w.reorder.held, 0);

    // A frame that fills a gap starts the wait for the next one anew.
    EXPECT_EQ(w.in(9, 6000), unsigned(WIFI_REORDER_HELD));
    EXPECT_EQ(w.in(11, 6000), unsigned(WIFI_REORDER_HELD));
    EXPECT_EQ(w.in(7, 6090), unsigned(WIFI_REORDER_RELEASED));
    EXPECT_EQ(w.expire(6100), 0u);
    EXPECT_EQ(w.expire(6190), 1u);
    EXPECT_EQ(w.out, (list{0, 2, 3, 6, 7, 9}));
}

TEST(WifiReorder, SequenceNumbersGoRoundAt4096)
{
    Window w(4090, 64);

    EXPECT_EQ(w.in(4090), unsigned(WIFI_REORDER_RELEASED));

    // Past the end, held ahead of 4091.
    EXPECT_EQ(w.in(4095), unsigned(WIFI_REORDER_HELD));
    EXPECT_EQ(w.in(0), unsigned(WIFI_REORDER_HELD));
    EXPECT_EQ(w.in(2), unsigned(WIFI_REORDER_HELD));
    EXPECT_EQ(w.in(4089), unsigned(WIFI_REORDER_OLD));

    for(unsigned n = 4091; n < 4095; n++) EXPECT_EQ(w.in(n), unsigned(WIFI_REORDER_RELEASED));

    EXPECT_EQ(w.out, (list{4090, 4091, 4092, 4093, 4094, 4095, 0}));
    EXPECT_EQ(w.reorder.start, 1);
    EXPECT_EQ(w.in(1), unsigned(WIFI_REORDER_RELEASED));
    EXPECT_EQ(w.reorder.start, 3);

    // The window moved across the end: 4080 to 47, then a Block Ack Request back round to 5.
    Window v(4000, 64);

    EXPECT_EQ(v.in(4094), unsigned(WIFI_REORDER_HELD));
    EXPECT_EQ(v.in(47), unsigned(WIFI_REORDER_HELD));
    EXPECT_EQ(v.out, (list{}));
    EXPECT_EQ(v.reorder.start, 4080);
    EXPECT_EQ(v.move(5), 20u);
    EXPECT_EQ(v.out, (list{4094}));
    EXPECT_EQ(v.reorder.start, 5);
    EXPECT_EQ(v.in(4095), unsigned(WIFI_REORDER_OLD));
}

TEST(WifiReorder, AFullWindowOutOfOrderIsReleasedInOrder)
{
    Window w(0, 64);

    // The 63 frames after the one missing, the last first: every frame of the pool but one.
    for(unsigned n = 63; n >= 1; n--) EXPECT_EQ(w.in(n), unsigned(WIFI_REORDER_HELD));

    EXPECT_EQ(w.reorder.held, 63);
    EXPECT_EQ(w.in(0), unsigned(WIFI_REORDER_RELEASED));
    ASSERT_EQ(w.out.size(), 64u);

    for(unsigned n = 0; n < 64; n++) EXPECT_EQ(w.out[n], n);

    EXPECT_EQ(w.pool->used, 0u);
}

TEST(WifiReorder, WhatCannotBeHeldIsDropped)
{
    Window  w(0, 64);
    uint8_t large[8] = {};

    // Longer than a frame of the pool.
    EXPECT_EQ(wifi_reorder_input(&w.reorder, w.pool.get(), 1, large, WIFI_FRAME_MAX + 1, 0, Window::release, &w),
              unsigned(WIFI_REORDER_DROPPED));

    // The pool taken by another window.
    w.pool->used = ~0ull;
    EXPECT_EQ(w.in(1), unsigned(WIFI_REORDER_DROPPED));
    EXPECT_EQ(w.reorder.held, 0);
    w.pool->used = 0;
    EXPECT_EQ(w.in(1), unsigned(WIFI_REORDER_HELD));
}

TEST(WifiReorder, EmptyingReleasesOrDrops)
{
    Window w(0, 64);

    w.in(5);
    w.in(3);
    w.in(9);
    EXPECT_EQ(wifi_reorder_flush(&w.reorder, w.pool.get(), Window::release, &w), 3u);
    EXPECT_EQ(w.out, (list{3, 5, 9}));
    EXPECT_EQ(w.reorder.held, 0);
    EXPECT_EQ(w.pool->used, 0u);

    // Without a release: dropped, the pool's frames free again.
    w.in(20);
    w.in(22);
    EXPECT_EQ(wifi_reorder_flush(&w.reorder, w.pool.get(), nullptr, nullptr), 2u);
    EXPECT_EQ(w.out, (list{3, 5, 9}));
    EXPECT_EQ(w.pool->used, 0u);
}

}  // namespace