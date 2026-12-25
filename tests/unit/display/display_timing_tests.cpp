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
 * @file display_timing_tests.cpp
 * @brief Tests of the display's refresh rate worked out from timings, from EDIDs for a mode, and from retraces seen.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "dev/display_timing.h"

namespace
{
/** Writes a detailed timing descriptor: the clock in 10 kHz units, active and blanking pixels and lines. */
void detailed(uint8_t *d, uint32_t clock, uint32_t hactive, uint32_t hblank, uint32_t vactive, uint32_t vblank,
              bool interlaced = false)
{
    std::memset(d, 0, 18);
    d[0]  = (uint8_t)clock;
    d[1]  = (uint8_t)(clock >> 8);
    d[2]  = (uint8_t)hactive;
    d[3]  = (uint8_t)hblank;
    d[4]  = (uint8_t)((hactive >> 8) << 4 | hblank >> 8);
    d[5]  = (uint8_t)vactive;
    d[6]  = (uint8_t)vblank;
    d[7]  = (uint8_t)((vactive >> 8) << 4 | vblank >> 8);
    d[17] = interlaced ? 0x80 : 0x18;
}

/** An EDID 1.4 of @p blocks blocks: a base block with 1920x1080 at 60 Hz preferred, a name, no standard timings. */
std::vector<uint8_t> edid(size_t blocks = 1)
{
    std::vector<uint8_t> e(128 * blocks, 0);
    const uint8_t        header[8] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};

    std::memcpy(e.data(), header, 8);
    e[18] = 1, e[19] = 4;
    detailed(&e[54], 14850, 1920, 280, 1080, 45);
    e[72 + 3] = 0xFC;  // The monitor's name.
    std::memcpy(&e[72 + 5], "MONITOR\n     ", 13);

    for(int i = 0; i < 8; i++) e[38 + i * 2] = e[38 + i * 2 + 1] = 0x01;

    e[126] = (uint8_t)(blocks - 1);

    return e;
}

/** Edges every @p period microseconds from @p start. */
std::vector<uint64_t> edges(size_t count, double period, uint64_t start = 1000000)
{
    std::vector<uint64_t> t;

    for(size_t i = 0; i < count; i++) t.push_back(start + (uint64_t)(i * period + 0.5));

    return t;
}
}  // namespace

TEST(DisplayTiming, FromTimings)
{
    // CEA-861's 1080p at 148.5 MHz, and at 148.5 / 1.001 MHz for 59.94 Hz, which an EDID's 10 kHz make 148.35.
    EXPECT_EQ(display_timing_millihertz(148500000, 2200, 1125), 60000u);
    EXPECT_EQ(display_timing_millihertz(148351648, 2200, 1125), 59940u);
    EXPECT_EQ(display_timing_millihertz(148350000, 2200, 1125), 59939u);
    // VGA's 640x480 at 25.175 MHz, and its 400-line modes, text and mode 13h, at 28.322 and 25.175 MHz.
    EXPECT_EQ(display_timing_millihertz(25175000, 800, 525), 59940u);
    EXPECT_EQ(display_timing_millihertz(28322000, 900, 449), 70087u);
    EXPECT_EQ(display_timing_millihertz(25175000, 800, 449), 70086u);
    // A 144 Hz panel: 2560x1440, CVT reduced blanking, 586.59 MHz.
    EXPECT_EQ(display_timing_millihertz(586590000, 2720, 1497), 144060u);
    EXPECT_EQ(display_timing_millihertz(25175000, 0, 525), 0u);
}

TEST(DisplayTiming, DetailedTimingOfTheMode)
{
    std::vector<uint8_t> e = edid();

    EXPECT_EQ(display_timing_from_edid(e.data(), e.size(), 1920, 1080), 60000u);
    // No timing of 1280x800 in it.
    EXPECT_EQ(display_timing_from_edid(e.data(), e.size(), 1280, 800), 0u);

    // A second detailed timing, 1280x800 at 75 Hz as QEMU makes its EDIDs: 106.5 MHz, 1680 by 845.
    detailed(&e[90], 10650, 1280, 400, 800, 45);
    EXPECT_EQ(display_timing_from_edid(e.data(), e.size(), 1280, 800), 75021u);
}

TEST(DisplayTiming, InterlacedTimingsAreNotTaken)
{
    std::vector<uint8_t> e = edid();

    detailed(&e[54], 7425, 1920, 280, 540, 22, true);
    EXPECT_EQ(display_timing_from_edid(e.data(), e.size(), 1920, 540), 0u);
    EXPECT_EQ(display_timing_from_edid(e.data(), e.size(), 1920, 1080), 0u);
}

TEST(DisplayTiming, DetailedTimingsOfTheCeaExtension)
{
    std::vector<uint8_t> e     = edid(2);
    uint8_t             *block = &e[128];

    block[0] = 0x02, block[1] = 3, block[2] = 4;
    // 720p at 50 Hz, 74.25 MHz over 1980 by 750, then 1080p at 50 Hz.
    detailed(&block[4], 7425, 1280, 700, 720, 30);
    detailed(&block[22], 14850, 1920, 720, 1080, 45);

    EXPECT_EQ(display_timing_from_edid(e.data(), e.size(), 1280, 720), 50000u);
    // The base block's comes first.
    EXPECT_EQ(display_timing_from_edid(e.data(), e.size(), 1920, 1080), 60000u);

    // An extension the EDID says it has but the firmware did not give is not read.
    EXPECT_EQ(display_timing_from_edid(e.data(), 128, 1280, 720), 0u);
    // Nor one of another kind.
    block[0] = 0x70;
    EXPECT_EQ(display_timing_from_edid(e.data(), e.size(), 1280, 720), 0u);
}

TEST(DisplayTiming, StandardTimings)
{
    std::vector<uint8_t> e = edid();

    e[38] = 0x81, e[39] = 0x8F;  // 1280x1024 (5:4) at 75 Hz.
    e[40] = 0x61, e[41] = 0x40;  // 1024x768 (4:3) at 60 Hz.
    e[42] = 0xB3, e[43] = 0x00;  // 1680x1050 (16:10) at 60 Hz.
    e[44] = 0xD1, e[45] = 0xC0;  // 1920x1080 (16:9) at 60 Hz: the detailed timing wins.

    EXPECT_EQ(display_timing_from_edid(e.data(), e.size(), 1280, 1024), 75000u);
    EXPECT_EQ(display_timing_from_edid(e.data(), e.size(), 1024, 768), 60000u);
    EXPECT_EQ(display_timing_from_edid(e.data(), e.size(), 1680, 1050), 60000u);
    EXPECT_EQ(display_timing_from_edid(e.data(), e.size(), 800, 600), 0u);

    // Before EDID 1.3 the first aspect ratio was 1:1.
    e[19] = 2;
    EXPECT_EQ(display_timing_from_edid(e.data(), e.size(), 1680, 1050), 0u);
    EXPECT_EQ(display_timing_from_edid(e.data(), e.size(), 1680, 1680), 60000u);
}

TEST(DisplayTiming, NotAnEdid)
{
    std::vector<uint8_t> e = edid();

    EXPECT_EQ(display_timing_from_edid(nullptr, 0, 1920, 1080), 0u);
    EXPECT_EQ(display_timing_from_edid(e.data(), 127, 1920, 1080), 0u);
    e[1] = 0;
    EXPECT_EQ(display_timing_from_edid(e.data(), e.size(), 1920, 1080), 0u);
}

TEST(DisplayTiming, FromRetraces)
{
    std::vector<uint64_t> t = edges(5, 1000000.0 / 59.94);

    EXPECT_EQ(display_timing_from_retraces(t.data(), t.size()), 59940u);

    t = edges(5, 1000000.0 / 70.087);
    EXPECT_EQ(display_timing_from_retraces(t.data(), t.size()), 70087u);

    // A few microseconds late, as interrupts delay the reads.
    t = edges(5, 1000000.0 / 60);
    t[2] += 40;
    EXPECT_NEAR(display_timing_from_retraces(t.data(), t.size()), 60000u, 5u);
}

TEST(DisplayTiming, NotRetraces)
{
    // Too few to tell.
    std::vector<uint64_t> t = edges(2, 16667);

    EXPECT_EQ(display_timing_from_retraces(t.data(), t.size()), 0u);

    // A bit turned over at every read, as QEMU's VGA does.
    t = edges(5, 2);
    EXPECT_EQ(display_timing_from_retraces(t.data(), t.size()), 0u);

    // Unevenly: a retrace missed.
    t = {0, 16667, 33333, 66667, 83333};
    EXPECT_EQ(display_timing_from_retraces(t.data(), t.size()), 0u);

    // Too slow for a display.
    t = edges(5, 100000);
    EXPECT_EQ(display_timing_from_retraces(t.data(), t.size()), 0u);

    // Out of order.
    t = {50000, 33333, 16667};
    EXPECT_EQ(display_timing_from_retraces(t.data(), t.size()), 0u);
}