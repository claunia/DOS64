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
 * @file pace_tests.cpp
 * @brief Unit tests for BTAUDIO.SYS's pace, from its own pace.c: packets due from the clock, no drift over a long
 * stream, late packets dropped, and the wait until the next one.
 */

#include <gtest/gtest.h>

#include "pace.h"

namespace
{

constexpr uint32_t rate = 48000;
constexpr uint32_t unit = 7 * 128;  ///< Seven SBC frames of 128 samples, as a media packet of 895 bytes carries.

TEST(Pace, LeadThenTheClock)
{
    pace     p;
    unsigned drop;

    pace_start(&p, rate, unit, 40, 200, 1000);

    // The lead, 1920 frames, is two whole packets at once.
    EXPECT_EQ(pace_due(&p, 1000, 64, &drop), 2u);
    EXPECT_EQ(drop, 0u);
    EXPECT_EQ(pace_due(&p, 1000, 64, &drop), 0u);

    // 2688 frames are due 16 ms later (768 + 1920): the third packet.
    EXPECT_EQ(pace_wait(&p, 1000), 16u);
    EXPECT_EQ(pace_due(&p, 1015, 64, &drop), 0u);
    EXPECT_EQ(pace_due(&p, 1016, 64, &drop), 1u);

    // At most what is asked for at once; the rest stays due.
    EXPECT_EQ(pace_due(&p, 1100, 1, &drop), 1u);
    EXPECT_EQ(pace_due(&p, 1100, 64, &drop), 3u);
    EXPECT_EQ(pace_wait(&p, 1100), 10u);
}

TEST(Pace, NoDriftOverAnHour)
{
    pace     p;
    unsigned drop;
    uint64_t packets = 0;

    pace_start(&p, rate, unit, 40, 200, 5);

    // A timer every 10 ms, give or take its jitter, for an hour.
    for(uint64_t now = 5; now <= 5 + 3600 * 1000ull; now += 9 + now % 3)
    {
        packets += pace_due(&p, now, 64, &drop);
        ASSERT_EQ(drop, 0u);
    }

    uint64_t frames = packets * unit, expected = 3600ull * rate + 1920;

    // Within a packet of the hour's frames and the lead: what the mixer was read for is what its clock gave.
    EXPECT_LE(frames, expected);
    EXPECT_GT(frames + unit, expected - 20 * rate / 1000);
    EXPECT_EQ(p.dropped, 0u);
}

TEST(Pace, LatePacketsAreDropped)
{
    pace     p;
    unsigned drop;

    pace_start(&p, rate, unit, 40, 200, 0);
    EXPECT_EQ(pace_due(&p, 0, 64, &drop), 2u);

    // Held up 150 ms: late, but within what is sent late.
    EXPECT_EQ(pace_due(&p, 150, 64, &drop), 8u);
    EXPECT_EQ(drop, 0u);

    // Held up a second: what is past the lead is dropped, the lead sent.
    unsigned sent = pace_due(&p, 1150, 64, &drop);

    EXPECT_EQ(drop, 51u);
    EXPECT_EQ(sent, 2u);
    EXPECT_EQ(p.dropped, 51u * unit);

    // And the clock goes on as before.
    EXPECT_EQ(p.done, 1150u * 48 + 1920 - (1150u * 48 + 1920) % unit);
    EXPECT_EQ(pace_due(&p, 1150, 64, &drop), 0u);
}

}  // namespace