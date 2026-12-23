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
 * @file vdmvidmap_tests.cpp
 * @brief Tests of which video memory the VDM shows a native DPMI client, and when the aliases go (D375).
 *
 * The window's pages are given as DOSBox's page handlers describe them in each kind of mode: the linear framebuffer
 * and an SVGA mode's banked window are plain memory, a planar mode or mode 13h's chain-4 is not, and a bank read from
 * one place and written to another is not either.
 */

#include "vidmap.h"

#include <gtest/gtest.h>

#include <vector>

namespace
{
constexpr uintptr_t memory = 0x40000000;  ///< Where the adapter's memory is kept, as the VDM's block.
constexpr uint32_t  vga    = 0xA0;        ///< The VGA window's first page.

/** A window of @p count pages from @p first, each plain memory from @p bank on. */
std::vector<uintptr_t> linear_window(uint32_t count, uintptr_t bank)
{
    std::vector<uintptr_t> hosts(count);

    for(uint32_t i = 0; i < count; i++) hosts[i] = memory + bank + uintptr_t{i} * VDM_VIDEO_PAGE;

    return hosts;
}

std::vector<VDM_VideoRun> mapped, unmapped;
bool                      refuse = false;

bool map(const VDM_VideoRun &run)
{
    if(refuse) return false;

    mapped.push_back(run);
    return true;
}

void unmap(const VDM_VideoRun &run) { unmapped.push_back(run); }

class VideoAliases : public ::testing::Test
{
protected:
    void SetUp() override
    {
        mapped.clear();
        unmapped.clear();
        refuse = false;
    }
};
}  // namespace

TEST(VideoRun, LinearFramebufferIsOneRun)
{
    // 8 MiB at E0000000h, all of the adapter's memory in order.
    constexpr uint32_t first = 0xE0000;
    const auto         hosts = linear_window(2048, 0);
    VDM_VideoRun       run;

    ASSERT_TRUE(VDM_VideoRunAt(hosts.data(), first, 2048, first + 700, run));
    EXPECT_EQ(run.linear, 0xE0000000u);
    EXPECT_EQ(run.host, memory);
    EXPECT_EQ(run.pages, 2048u);
}

TEST(VideoRun, BankedWindowShowsTheBank)
{
    // A VESA mode's 64 KiB window at A0000h on bank 3; B0000h to BFFFFh are not the adapter's then.
    std::vector<uintptr_t> hosts = linear_window(16, 3 * 0x10000);
    hosts.resize(32, 0);
    VDM_VideoRun run;

    ASSERT_TRUE(VDM_VideoRunAt(hosts.data(), vga, 32, 0xA5, run));
    EXPECT_EQ(run.linear, 0xA0000u);
    EXPECT_EQ(run.host, memory + 0x30000);
    EXPECT_EQ(run.pages, 16u);
    EXPECT_FALSE(VDM_VideoRunAt(hosts.data(), vga, 32, 0xB2, run));
}

TEST(VideoRun, PlanarAndChain4ModesAreNotShown)
{
    // Mode X's planes and mode 13h's chain-4 go through DOSBox's handlers: no page is plain memory.
    const std::vector<uintptr_t> hosts(32, 0);
    VDM_VideoRun                 run;

    for(uint32_t page = vga; page < vga + 32; page++) EXPECT_FALSE(VDM_VideoRunAt(hosts.data(), vga, 32, page, run));
}

TEST(VideoRun, RunStopsWhereTheMemoryDoesNotFollow)
{
    // A 128 KiB window whose second half wraps to the memory's start, as at the last bank.
    std::vector<uintptr_t> hosts = linear_window(32, 0x70000);

    for(uint32_t i = 16; i < 32; i++) hosts[i] = memory + (i - 16) * VDM_VIDEO_PAGE;

    VDM_VideoRun run;

    ASSERT_TRUE(VDM_VideoRunAt(hosts.data(), vga, 32, 0xA3, run));
    EXPECT_EQ(run.linear, 0xA0000u);
    EXPECT_EQ(run.pages, 16u);
    ASSERT_TRUE(VDM_VideoRunAt(hosts.data(), vga, 32, 0xBF, run));
    EXPECT_EQ(run.linear, 0xB0000u);
    EXPECT_EQ(run.host, memory);
    EXPECT_EQ(run.pages, 16u);
}

TEST(VideoRun, UnalignedOrOutsideIsNotShown)
{
    std::vector<uintptr_t> hosts = linear_window(16, 0);
    VDM_VideoRun           run;

    EXPECT_FALSE(VDM_VideoRunAt(hosts.data(), vga, 16, 0x9F, run));
    EXPECT_FALSE(VDM_VideoRunAt(hosts.data(), vga, 16, 0xB0, run));
    hosts[4] += 16;
    EXPECT_FALSE(VDM_VideoRunAt(hosts.data(), vga, 16, 0xA4, run));
    ASSERT_TRUE(VDM_VideoRunAt(hosts.data(), vga, 16, 0xA2, run));
    EXPECT_EQ(run.pages, 4u);
}

TEST_F(VideoAliases, ShownUntilTheAdapterChanges)
{
    VDM_VideoAliases aliases(map, unmap);
    const auto       window = linear_window(16, 0);
    const auto       lfb    = linear_window(2048, 0);
    VDM_VideoRun     run;

    ASSERT_TRUE(VDM_VideoRunAt(window.data(), vga, 16, 0xA0, run));
    EXPECT_TRUE(aliases.show(run));
    ASSERT_TRUE(VDM_VideoRunAt(lfb.data(), 0xE0000, 2048, 0xE0000, run));
    EXPECT_TRUE(aliases.show(run));
    EXPECT_EQ(mapped.size(), 2u);
    EXPECT_TRUE(aliases.shown(0xAFFFF));
    EXPECT_FALSE(aliases.shown(0xB0000));
    EXPECT_TRUE(aliases.shown(0xE07FFFFF));

    // A bank switch: every alias goes, and the next access shows the new bank.
    aliases.clear();
    EXPECT_EQ(unmapped.size(), 2u);
    EXPECT_FALSE(aliases.shown(0xA0000));
    const auto bank = linear_window(16, 0x10000);
    ASSERT_TRUE(VDM_VideoRunAt(bank.data(), vga, 16, 0xA8, run));
    EXPECT_TRUE(aliases.show(run));
    EXPECT_EQ(mapped.back().host, memory + 0x10000);
}

TEST_F(VideoAliases, NeverShownTwice)
{
    VDM_VideoAliases aliases(map, unmap);
    const auto       window = linear_window(16, 0);
    VDM_VideoRun     run;

    ASSERT_TRUE(VDM_VideoRunAt(window.data(), vga, 16, 0xA0, run));
    EXPECT_TRUE(aliases.show(run));
    EXPECT_FALSE(aliases.show(run));
    EXPECT_FALSE(aliases.show(VDM_VideoRun{0xAF000, memory, 2}));
    EXPECT_EQ(mapped.size(), 1u);
    EXPECT_FALSE(aliases.show(VDM_VideoRun{0xB0000, memory, 0}));
}

TEST_F(VideoAliases, RefusedAliasIsNotKept)
{
    VDM_VideoAliases aliases(map, unmap);

    refuse = true;
    EXPECT_FALSE(aliases.show(VDM_VideoRun{0xA0000, memory, 16}));
    EXPECT_FALSE(aliases.shown(0xA0000));
    aliases.clear();
    EXPECT_TRUE(unmapped.empty());
}