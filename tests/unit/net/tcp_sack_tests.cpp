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
 * @file tcp_sack_tests.cpp
 * @brief Tests of TCP's scoreboard: RFC 6675's Update(), IsLost(), SetPipe() and NextSeg(), by their definitions.
 *
 * Sequence numbers start just before the wrap, so that every comparison crosses it. Segments are 1000 bytes long.
 */

#include <gtest/gtest.h>

#include <initializer_list>
#include <utility>
#include <vector>

extern "C"
{
#include "core/tcp_sack.h"
}

namespace
{
const uint32_t kBase = 0xFFFFF000u;  ///< The cumulative ACK: segment 0 starts here, and segment 5 past the wrap.
const uint32_t kMss  = 1000;

uint32_t At(uint32_t segment, uint32_t bytes = 0) { return kBase + segment * kMss + bytes; }

/** A scoreboard told of runs of whole segments, [first, last) each, with data sent up to @p high segments. */
net_tcp_scoreboard Board(std::initializer_list<std::pair<uint32_t, uint32_t>> runs, uint32_t high = 10)
{
    net_tcp_scoreboard         board = {};
    std::vector<net_tcp_range> blocks;

    for(auto [first, last] : runs) blocks.push_back({At(first), At(last)});

    tcp_sack_update(&board, kBase, At(high), blocks.data(), (unsigned)blocks.size());
    return board;
}
}  // namespace

TEST(TcpSack, UpdateJoinsRunsAndCountsWhatIsNew)
{
    net_tcp_scoreboard board   = {};
    net_tcp_range      first[] = {
        {At(4), At(5)}
    };
    net_tcp_range second[] = {
        {At(5), At(6)},
        {At(4), At(5)}
    };  // Touches it: one run, a segment new.
    net_tcp_range third[] = {
        {At(8), At(9)},
        {At(4), At(6)}
    };  // Apart: a second run.
    net_tcp_range fourth[] = {
        {At(5, 500), At(8, 500)}
    };  // Overlaps both and the hole between.
    net_tcp_range dsack[] = {
        {At(0) - 2000, At(0) - 1000}
    };  // Below the ACK (RFC 2883): nothing.
    net_tcp_range past[] = {
        { At(9), At(12)},
        {At(12), At(11)}
    };  // Past what was sent, and backwards.

    EXPECT_EQ(kMss, tcp_sack_update(&board, kBase, At(10), first, 1));
    EXPECT_EQ(kMss, tcp_sack_update(&board, kBase, At(10), second, 2));
    ASSERT_EQ(1, board.count);
    EXPECT_EQ(At(4), board.run[0].start);
    EXPECT_EQ(At(6), board.run[0].end);

    EXPECT_EQ(kMss, tcp_sack_update(&board, kBase, At(10), third, 2));
    ASSERT_EQ(2, board.count);
    EXPECT_EQ(0u, tcp_sack_update(&board, kBase, At(10), third, 2));  // Told again: not a duplicate ACK.

    EXPECT_EQ(2 * kMss, tcp_sack_update(&board, kBase, At(10), fourth, 1));
    ASSERT_EQ(1, board.count);
    EXPECT_EQ(At(4), board.run[0].start);
    EXPECT_EQ(At(9), board.run[0].end);

    EXPECT_EQ(0u, tcp_sack_update(&board, kBase, At(10), dsack, 1));
    EXPECT_EQ(kMss, tcp_sack_update(&board, kBase, At(10), past, 2));
    ASSERT_EQ(1, board.count);
    EXPECT_EQ(At(10), board.run[0].end);

    // The cumulative ACK takes what it covers: half the run, then all of it.
    EXPECT_EQ(0u, tcp_sack_update(&board, At(6), At(10), nullptr, 0));
    ASSERT_EQ(1, board.count);
    EXPECT_EQ(At(6), board.run[0].start);
    EXPECT_EQ(0u, tcp_sack_update(&board, At(10), At(10), nullptr, 0));
    EXPECT_EQ(0, board.count);
}

TEST(TcpSack, ForgetsTheHighestRunWhenFull)
{
    net_tcp_scoreboard board = {};

    // Every other segment from the second: one run more than there is room for, the highest told last.
    for(uint32_t i = 0; i <= NET_TCP_SACKED; i++)
    {
        net_tcp_range block = {At(1 + 2 * i), At(2 + 2 * i)};

        // The last one is new, which makes the ACK a duplicate one, even if there is no room to keep it.
        EXPECT_EQ(kMss, tcp_sack_update(&board, kBase, At(100), &block, 1));
    }

    ASSERT_EQ(NET_TCP_SACKED, board.count);
    EXPECT_FALSE(tcp_sack_holds(&board, At(1 + 2 * NET_TCP_SACKED)));
    EXPECT_EQ(At(2 * NET_TCP_SACKED), board.run[NET_TCP_SACKED - 1].end);

    // A lower one comes in place of the highest.
    net_tcp_range low = {At(0, 100), At(0, 200)};

    EXPECT_EQ(100u, tcp_sack_update(&board, kBase, At(100), &low, 1));
    ASSERT_EQ(NET_TCP_SACKED, board.count);
    EXPECT_EQ(At(0, 100), board.run[0].start);
    EXPECT_EQ(At(2 * NET_TCP_SACKED - 2), board.run[NET_TCP_SACKED - 1].end);

    tcp_sack_clear(&board);
    EXPECT_EQ(0, board.count);
}

TEST(TcpSack, IsLostWithThreeRunsOrMoreThanTwoSegmentsAbove)
{
    // Two whole segments above are not enough; a byte more is (RFC 6675's (DupThresh - 1) * SMSS bytes).
    net_tcp_scoreboard two   = Board({
                           {1, 3}
    }),
                       three = Board({{1, 4}});

    EXPECT_FALSE(tcp_sack_is_lost(&two, At(0), kMss));
    EXPECT_TRUE(tcp_sack_is_lost(&three, At(0), kMss));

    net_tcp_scoreboard more = Board({
        {1, 3}
    });
    net_tcp_range      byte = {At(5), At(5, 1)};

    tcp_sack_update(&more, kBase, At(10), &byte, 1);
    EXPECT_TRUE(tcp_sack_is_lost(&more, At(0), kMss));
    EXPECT_FALSE(tcp_sack_is_lost(&more, At(4), kMss));

    // Three runs of a byte each: DupThresh discontiguous SACKs.
    net_tcp_scoreboard small   = {};
    net_tcp_range      bytes[] = {
        {At(1), At(1, 1)},
        {At(2), At(2, 1)},
        {At(3), At(3, 1)}
    };

    tcp_sack_update(&small, kBase, At(10), bytes, 3);
    EXPECT_TRUE(tcp_sack_is_lost(&small, At(0), kMss));
    EXPECT_FALSE(tcp_sack_is_lost(&small, At(1, 1), kMss));

    // Nothing above the highest run is lost.
    net_tcp_scoreboard high = Board({
        {1, 9}
    });

    EXPECT_FALSE(tcp_sack_is_lost(&high, At(9), kMss));
}

TEST(TcpSack, SetPipeCountsWhatIsNotLostAndWhatWasSentAgain)
{
    // Holes: [0,3) lost under three runs; [4,5) and [6,7) not, with two and one above; and the tail [8,10).
    net_tcp_scoreboard board = Board({
        {3, 4},
        {5, 6},
        {7, 8}
    });

    EXPECT_EQ(4 * kMss, tcp_sack_pipe(&board, kBase, At(10), kBase, kMss));

    // The first lost segment sent again is in the network again; one not lost, sent again, counts twice.
    EXPECT_EQ(5 * kMss, tcp_sack_pipe(&board, kBase, At(10), At(1), kMss));
    EXPECT_EQ(8 * kMss, tcp_sack_pipe(&board, kBase, At(10), At(6), kMss));

    // Without SACK information, all that was sent.
    net_tcp_scoreboard empty = {};

    EXPECT_EQ(10 * kMss, tcp_sack_pipe(&empty, kBase, At(10), kBase, kMss));
}

TEST(TcpSack, NextSegFollowsTheRulesInTheirOrder)
{
    net_tcp_scoreboard board = Board({
        {3, 4},
        {5, 6},
        {7, 8}
    });
    uint32_t           seq = 0, length = 0;

    // Rule 1: the lost hole, a segment at a time from HighRxt.
    EXPECT_EQ(TCP_NEXT_LOST, tcp_sack_next(&board, kBase, At(10), kBase, kMss, true, false, &seq, &length));
    EXPECT_EQ(At(0), seq);
    EXPECT_EQ(kMss, length);
    EXPECT_EQ(TCP_NEXT_LOST, tcp_sack_next(&board, kBase, At(10), At(2, 500), kMss, true, false, &seq, &length));
    EXPECT_EQ(At(2, 500), seq);
    EXPECT_EQ(500u, length);  // Never into what was SACKed.

    // Rule 2 comes before rule 3: new data, when there is some the window takes.
    EXPECT_EQ(TCP_NEXT_NEW, tcp_sack_next(&board, kBase, At(10), At(3), kMss, true, false, &seq, &length));
    EXPECT_EQ(At(10), seq);

    // Rule 3: the holes not deemed lost below the highest run.
    EXPECT_EQ(TCP_NEXT_HOLE, tcp_sack_next(&board, kBase, At(10), At(3), kMss, false, true, &seq, &length));
    EXPECT_EQ(At(4), seq);
    EXPECT_EQ(TCP_NEXT_HOLE, tcp_sack_next(&board, kBase, At(10), At(5), kMss, false, true, &seq, &length));
    EXPECT_EQ(At(6), seq);

    // Rule 4: once those are sent, the rescue retransmission ends with the highest byte not SACKed, if allowed.
    EXPECT_EQ(TCP_NEXT_NONE, tcp_sack_next(&board, kBase, At(10), At(7), kMss, false, false, &seq, &length));
    EXPECT_EQ(TCP_NEXT_RESCUE, tcp_sack_next(&board, kBase, At(10), At(7), kMss, false, true, &seq, &length));
    EXPECT_EQ(At(9), seq);
    EXPECT_EQ(kMss, length);

    // Not of what was sent again already.
    EXPECT_EQ(TCP_NEXT_NONE, tcp_sack_next(&board, kBase, At(10), At(10), kMss, false, true, &seq, &length));

    // When the highest run reaches HighData, the bytes below it were sent again by rule 3: no rescue.
    net_tcp_scoreboard tail = Board({
        {2,  3},
        {8, 10}
    });

    EXPECT_EQ(TCP_NEXT_HOLE, tcp_sack_next(&tail, kBase, At(10), At(3), kMss, false, true, &seq, &length));
    EXPECT_EQ(TCP_NEXT_NONE, tcp_sack_next(&tail, kBase, At(10), At(8), kMss, false, true, &seq, &length));

    // Without runs, the rescue is the last segment, past the one sent again at the recovery's start.
    net_tcp_scoreboard none = {};

    EXPECT_EQ(TCP_NEXT_RESCUE, tcp_sack_next(&none, kBase, At(10), At(1), kMss, false, true, &seq, &length));
    EXPECT_EQ(At(9), seq);
    EXPECT_EQ(TCP_NEXT_NONE, tcp_sack_next(&none, kBase, At(1), At(1), kMss, false, true, &seq, &length));

    // Nothing outstanding that is not SACKed: nothing.
    net_tcp_scoreboard all = Board({
        {0, 10}
    });

    EXPECT_EQ(TCP_NEXT_NONE, tcp_sack_next(&all, kBase, At(10), kBase, kMss, false, true, &seq, &length));
}

TEST(TcpSack, UnsackedSkipsRunsAndTellsWhereTheNextBegins)
{
    net_tcp_scoreboard board = Board({
        {3, 4},
        {4, 6},
        {7, 8}
    });
    uint32_t           limit = 0;

    EXPECT_EQ(At(0), tcp_sack_unsacked(&board, At(0), At(10), &limit));
    EXPECT_EQ(At(3), limit);
    EXPECT_EQ(At(6), tcp_sack_unsacked(&board, At(3, 10), At(10), &limit));
    EXPECT_EQ(At(7), limit);
    EXPECT_EQ(At(8), tcp_sack_unsacked(&board, At(7), At(10), &limit));
    EXPECT_EQ(At(10), limit);
    EXPECT_TRUE(tcp_sack_holds(&board, At(5, 999)));
    EXPECT_FALSE(tcp_sack_holds(&board, At(6)));
}