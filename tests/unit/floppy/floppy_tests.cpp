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
 * @file floppy_tests.cpp
 * @brief Unit tests for the floppy formats, the drives that take them and FORMAT's choice of one.
 */

#include <set>
#include <vector>

#include <gtest/gtest.h>

#include <floppy/floppy.h>

namespace
{

uint32_t Kib(const floppy_format *f) { return floppy_format_sectors(f) / 2; }

TEST(FloppyFormats, SizesMatchTheirShape)
{
    size_t               count;
    const floppy_format *all = floppy_formats(&count);

    ASSERT_EQ(count, 9u);

    for(size_t i = 0; i < count; i++) EXPECT_EQ(Kib(&all[i]), all[i].kib) << all[i].kib;

    EXPECT_EQ(floppy_format_find(1440)->sectors, 18);
    EXPECT_EQ(floppy_format_find(1680)->interleave, 2);
    EXPECT_TRUE(floppy_format_find(1680)->dmf);
    EXPECT_EQ(floppy_format_find(1234), nullptr);
    EXPECT_EQ(floppy_format_shaped(40, 1, 8)->kib, 160);
    EXPECT_EQ(floppy_format_shaped(80, 2, 15)->kib, 1200);
    EXPECT_EQ(floppy_format_shaped(80, 1, 18), nullptr);
}

TEST(FloppyFormats, MediaBytesAreDos)
{
    EXPECT_EQ(floppy_format_find(160)->media, 0xFE);
    EXPECT_EQ(floppy_format_find(180)->media, 0xFC);
    EXPECT_EQ(floppy_format_find(320)->media, 0xFF);
    EXPECT_EQ(floppy_format_find(360)->media, 0xFD);
    EXPECT_EQ(floppy_format_find(720)->media, 0xF9);
    EXPECT_EQ(floppy_format_find(1200)->media, 0xF9);
    EXPECT_EQ(floppy_format_find(1440)->media, 0xF0);
    EXPECT_EQ(floppy_format_find(2880)->media, 0xF0);
}

TEST(FloppyDrives, Modes)
{
    floppy_mode m;

    ASSERT_TRUE(floppy_mode_for(FLOPPY_DRIVE_1440K, floppy_format_find(1440), &m));
    EXPECT_EQ(m.rate, FLOPPY_RATE_500K);
    EXPECT_EQ(m.gap_rw, 0x1B);
    EXPECT_EQ(m.gap_format, 0x6C);
    EXPECT_FALSE(m.double_step);

    ASSERT_TRUE(floppy_mode_for(FLOPPY_DRIVE_1440K, floppy_format_find(720), &m));
    EXPECT_EQ(m.rate, FLOPPY_RATE_250K);

    ASSERT_TRUE(floppy_mode_for(FLOPPY_DRIVE_1200K, floppy_format_find(360), &m));
    EXPECT_EQ(m.rate, FLOPPY_RATE_300K);
    EXPECT_TRUE(m.double_step);

    ASSERT_TRUE(floppy_mode_for(FLOPPY_DRIVE_360K, floppy_format_find(360), &m));
    EXPECT_EQ(m.rate, FLOPPY_RATE_250K);
    EXPECT_FALSE(m.double_step);

    ASSERT_TRUE(floppy_mode_for(FLOPPY_DRIVE_2880K, floppy_format_find(2880), &m));
    EXPECT_EQ(m.rate, FLOPPY_RATE_1M);

    EXPECT_FALSE(floppy_mode_for(FLOPPY_DRIVE_1440K, floppy_format_find(2880), &m));
    EXPECT_FALSE(floppy_mode_for(FLOPPY_DRIVE_720K, floppy_format_find(1440), &m));
    EXPECT_FALSE(floppy_mode_for(FLOPPY_DRIVE_360K, floppy_format_find(1200), &m));
    EXPECT_FALSE(floppy_mode_for(FLOPPY_DRIVE_1200K, floppy_format_find(720), &m));
    EXPECT_FALSE(floppy_mode_for(FLOPPY_DRIVE_1440K, floppy_format_find(360), &m));
    EXPECT_FALSE(floppy_mode_for(FLOPPY_DRIVE_NONE, floppy_format_find(1440), &m));
}

TEST(FloppyDrives, FormatsStartWithTheDrivesOwn)
{
    const floppy_format *list[16];
    size_t               n = floppy_drive_formats(FLOPPY_DRIVE_2880K, list, 16);

    ASSERT_EQ(n, 4u);
    EXPECT_EQ(list[0]->kib, 2880);
    EXPECT_EQ(list[1]->kib, 1680);
    EXPECT_EQ(list[2]->kib, 1440);
    EXPECT_EQ(list[3]->kib, 720);

    n = floppy_drive_formats(FLOPPY_DRIVE_1200K, list, 16);
    ASSERT_EQ(n, 5u);
    EXPECT_EQ(list[0]->kib, 1200);
    EXPECT_EQ(list[4]->kib, 160);

    EXPECT_EQ(floppy_drive_formats(FLOPPY_DRIVE_360K, list, 16), 4u);
    EXPECT_EQ(list[0]->kib, 360);
    EXPECT_EQ(floppy_drive_formats(FLOPPY_DRIVE_720K, list, 16), 1u);
    EXPECT_EQ(floppy_drive_formats(FLOPPY_DRIVE_NONE, list, 16), 0u);
    EXPECT_EQ(floppy_drive_formats(FLOPPY_DRIVE_1440K, list, 2), 2u);
}

TEST(FloppyDrives, MatchByRateSectorsAndHeads)
{
    EXPECT_EQ(floppy_match(FLOPPY_DRIVE_1440K, FLOPPY_RATE_500K, 18, 2)->kib, 1440);
    EXPECT_EQ(floppy_match(FLOPPY_DRIVE_1440K, FLOPPY_RATE_500K, 21, 2)->kib, 1680);
    EXPECT_EQ(floppy_match(FLOPPY_DRIVE_1440K, FLOPPY_RATE_250K, 9, 2)->kib, 720);
    EXPECT_EQ(floppy_match(FLOPPY_DRIVE_1200K, FLOPPY_RATE_300K, 8, 1)->kib, 160);
    EXPECT_EQ(floppy_match(FLOPPY_DRIVE_360K, FLOPPY_RATE_250K, 9, 2)->kib, 360);
    EXPECT_EQ(floppy_match(FLOPPY_DRIVE_1440K, FLOPPY_RATE_1M, 36, 2), nullptr);
    EXPECT_EQ(floppy_match(FLOPPY_DRIVE_1440K, FLOPPY_RATE_500K, 9, 2), nullptr);
}

TEST(FloppyGeometry, Chs)
{
    const floppy_format *f = floppy_format_find(1440);
    uint8_t              c, h, s;

    floppy_chs(f, 0, &c, &h, &s);
    EXPECT_EQ((int)c * 100 + h * 10 + s, 1);
    floppy_chs(f, 17, &c, &h, &s);
    EXPECT_EQ(s, 18);
    EXPECT_EQ(h, 0);
    floppy_chs(f, 18, &c, &h, &s);
    EXPECT_EQ(s, 1);
    EXPECT_EQ(h, 1);
    EXPECT_EQ(c, 0);
    floppy_chs(f, 36, &c, &h, &s);
    EXPECT_EQ(c, 1);
    EXPECT_EQ(h, 0);
    floppy_chs(f, 2879, &c, &h, &s);
    EXPECT_EQ(c, 79);
    EXPECT_EQ(h, 1);
    EXPECT_EQ(s, 18);

    floppy_chs(floppy_format_find(180), 9, &c, &h, &s);
    EXPECT_EQ(c, 1);
    EXPECT_EQ(h, 0);
    EXPECT_EQ(s, 1);
}

TEST(FloppyGeometry, TrackIds)
{
    uint8_t ids[64 * 4];
    size_t  n = floppy_track_ids(floppy_format_find(1440), 5, 1, ids);

    ASSERT_EQ(n, 18u);

    for(size_t i = 0; i < n; i++)
    {
        EXPECT_EQ(ids[i * 4], 5);
        EXPECT_EQ(ids[i * 4 + 1], 1);
        EXPECT_EQ(ids[i * 4 + 2], i + 1);
        EXPECT_EQ(ids[i * 4 + 3], 2);
    }

    // DMF's 21 sectors are two apart: 1, 12, 2, 13, ...
    n = floppy_track_ids(floppy_format_find(1680), 0, 0, ids);
    ASSERT_EQ(n, 21u);
    EXPECT_EQ(ids[2], 1);
    EXPECT_EQ(ids[6], 12);
    EXPECT_EQ(ids[10], 2);
    EXPECT_EQ(ids[14], 13);

    std::set<int> seen;

    for(size_t i = 0; i < n; i++) seen.insert(ids[i * 4 + 2]);

    EXPECT_EQ(seen.size(), 21u);
    EXPECT_EQ(*seen.begin(), 1);
    EXPECT_EQ(*seen.rbegin(), 21);
}

TEST(FloppyFormatSwitches, ParseSize)
{
    EXPECT_EQ(floppy_parse_size("160"), 160);
    EXPECT_EQ(floppy_parse_size("160K"), 160);
    EXPECT_EQ(floppy_parse_size("360kb"), 360);
    EXPECT_EQ(floppy_parse_size("720"), 720);
    EXPECT_EQ(floppy_parse_size("1.2"), 1200);
    EXPECT_EQ(floppy_parse_size("1.2M"), 1200);
    EXPECT_EQ(floppy_parse_size("1200"), 1200);
    EXPECT_EQ(floppy_parse_size("1.44"), 1440);
    EXPECT_EQ(floppy_parse_size("1.44MB"), 1440);
    EXPECT_EQ(floppy_parse_size("1440K"), 1440);
    EXPECT_EQ(floppy_parse_size("1.68"), 1680);
    EXPECT_EQ(floppy_parse_size("2.88"), 2880);
    EXPECT_EQ(floppy_parse_size("2880"), 2880);
    EXPECT_EQ(floppy_parse_size("1.25"), 0);
    EXPECT_EQ(floppy_parse_size("100"), 0);
    EXPECT_EQ(floppy_parse_size(""), 0);
    EXPECT_EQ(floppy_parse_size("1.44X"), 0);
    EXPECT_EQ(floppy_parse_size("M"), 0);
}

floppy_choice Choose(floppy_drive drive, floppy_request r, uint16_t *kib)
{
    const floppy_format *f;
    floppy_choice        c = floppy_choose(drive, &r, &f);

    *kib = f ? f->kib : 0;
    return c;
}

TEST(FloppyFormatSwitches, Choose)
{
    uint16_t kib;

    EXPECT_EQ(Choose(FLOPPY_DRIVE_1440K, {}, &kib), FLOPPY_CHOICE_OK);
    EXPECT_EQ(kib, 1440);
    EXPECT_EQ(Choose(FLOPPY_DRIVE_1200K, {}, &kib), FLOPPY_CHOICE_OK);
    EXPECT_EQ(kib, 1200);
    EXPECT_EQ(Choose(FLOPPY_DRIVE_1440K, {.kib = 720}, &kib), FLOPPY_CHOICE_OK);
    EXPECT_EQ(kib, 720);
    EXPECT_EQ(Choose(FLOPPY_DRIVE_1440K, {.kib = 2880}, &kib), FLOPPY_CHOICE_UNSUPPORTED);
    EXPECT_EQ(Choose(FLOPPY_DRIVE_1440K, {.tracks = 80, .sectors = 9}, &kib), FLOPPY_CHOICE_OK);
    EXPECT_EQ(kib, 720);
    EXPECT_EQ(Choose(FLOPPY_DRIVE_2880K, {.tracks = 80, .sectors = 36}, &kib), FLOPPY_CHOICE_OK);
    EXPECT_EQ(kib, 2880);
    EXPECT_EQ(Choose(FLOPPY_DRIVE_1440K, {.tracks = 80}, &kib), FLOPPY_CHOICE_INCOMPATIBLE);
    EXPECT_EQ(Choose(FLOPPY_DRIVE_1440K, {.tracks = 80, .sectors = 10}, &kib), FLOPPY_CHOICE_UNKNOWN);
    EXPECT_EQ(Choose(FLOPPY_DRIVE_1440K, {.kib = 720, .tracks = 80, .sectors = 9}, &kib), FLOPPY_CHOICE_INCOMPATIBLE);

    // /4, /1 and /8 on a 1.2M drive.
    EXPECT_EQ(Choose(FLOPPY_DRIVE_1200K, {.four = true}, &kib), FLOPPY_CHOICE_OK);
    EXPECT_EQ(kib, 360);
    EXPECT_EQ(Choose(FLOPPY_DRIVE_1200K, {.one_side = true, .four = true}, &kib), FLOPPY_CHOICE_OK);
    EXPECT_EQ(kib, 180);
    EXPECT_EQ(Choose(FLOPPY_DRIVE_1200K, {.eight = true}, &kib), FLOPPY_CHOICE_OK);
    EXPECT_EQ(kib, 320);
    EXPECT_EQ(Choose(FLOPPY_DRIVE_360K, {.one_side = true, .eight = true}, &kib), FLOPPY_CHOICE_OK);
    EXPECT_EQ(kib, 160);
    EXPECT_EQ(Choose(FLOPPY_DRIVE_360K, {.tracks = 40, .sectors = 8, .one_side = true}, &kib), FLOPPY_CHOICE_OK);
    EXPECT_EQ(kib, 160);
    EXPECT_EQ(Choose(FLOPPY_DRIVE_1440K, {.four = true}, &kib), FLOPPY_CHOICE_UNSUPPORTED);
    EXPECT_EQ(Choose(FLOPPY_DRIVE_1440K, {.kib = 720, .one_side = true}, &kib), FLOPPY_CHOICE_INCOMPATIBLE);
}

}  // namespace