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
 * @file xdf_tests.cpp
 * @brief Unit tests for the XDF layouts: where each logical sector is, on the disk and in an image file, and the
 *        tracks' formats, checked against the layout fdutils' xdfcopy found on its own.
 */

#include <algorithm>
#include <map>
#include <set>
#include <tuple>
#include <vector>

#include <gtest/gtest.h>

#include <floppy/floppy.h>
#include <floppy/xdf.h>

namespace
{

using Sector = std::tuple<int, int, int>;  // cylinder, head, ID

const xdf_format *Format(int sectors)
{
    for(size_t i = 0; const xdf_format *f = xdf_format_at(i); i++)
        if(f->sectors == sectors) return f;

    return nullptr;
}

xdf_place Locate(const xdf_format *f, uint32_t lba, bool image)
{
    xdf_place place{};

    EXPECT_TRUE(xdf_locate(f, lba, image, &place)) << lba;
    return place;
}

/** The sectors that hold data, with their sizes. */
std::map<Sector, int> Physical(const xdf_format *f)
{
    std::map<Sector, int> all;
    xdf_sector            sectors[XDF_MAX_TRACK];

    for(int c = 0; c < XDF_CYLINDERS; c++)
        for(int h = 0; h < XDF_HEADS; h++)
        {
            size_t n = xdf_track_sectors(f, (uint8_t)c, (uint8_t)h, sectors, XDF_MAX_TRACK);

            for(size_t i = 0; i < n; i++) all[{c, h, sectors[i].id}] = 128 << sectors[i].size_code;
        }

    return all;
}

TEST(Xdf, FormatsAndTotals)
{
    ASSERT_NE(Format(19), nullptr);
    ASSERT_NE(Format(23), nullptr);
    EXPECT_EQ(xdf_total(Format(19)), 3040u);
    ASSERT_NE(Format(46), nullptr);
    EXPECT_EQ(xdf_total(Format(23)), 3680u);
    EXPECT_EQ(xdf_total(Format(46)), 7360u);
    EXPECT_EQ(xdf_format_at(3), nullptr);
    EXPECT_EQ(Format(19)->rate, FLOPPY_RATE_500K);
    EXPECT_EQ(Format(23)->rate, FLOPPY_RATE_500K);
    EXPECT_EQ(Format(46)->rate, FLOPPY_RATE_1M_SHORT);

    xdf_place place;

    EXPECT_FALSE(xdf_locate(Format(23), 3680, false, &place));
}

TEST(Xdf, RecognisedByTheBootSector)
{
    uint8_t boot[512] = {};

    // XDF's 3.5" BIOS parameter block, as on IBM's disks.
    const uint8_t bpb[] = {0x00, 0x02, 0x01, 0x01, 0x00, 0x02, 0xE0, 0x00, 0x60,
                           0x0E, 0xF0, 0x0B, 0x00, 0x17, 0x00, 0x02, 0x00};

    std::copy(bpb, bpb + sizeof(bpb), boot + 11);
    EXPECT_EQ(xdf_format_of(boot), Format(23));

    boot[24] = 18;  // A 1.44M disk's sectors per track.
    EXPECT_EQ(xdf_format_of(boot), nullptr);

    // The 3.68 MB one, as XDFCOPY holds it: 7360 sectors, 22 to a FAT, 46 a track.
    const uint8_t bpb_ed[] = {0x00, 0x02, 0x01, 0x01, 0x00, 0x02, 0xE0, 0x00, 0xC0,
                              0x1C, 0xF9, 0x16, 0x00, 0x2E, 0x00, 0x02, 0x00};

    std::copy(bpb_ed, bpb_ed + sizeof(bpb_ed), boot + 11);
    EXPECT_EQ(xdf_format_of(boot), Format(46));
}

/** A logical sector's place: kind, cylinder, head, ID, size code and offset. */
void ExpectPlace(const xdf_format *f, uint32_t lba, bool image, xdf_kind kind, int c, int h, int id, int size,
                 int offset)
{
    xdf_place p = Locate(f, lba, image);

    EXPECT_EQ(p.kind, kind) << lba;
    if(kind == XDF_NONE) return;
    EXPECT_EQ(std::make_tuple(p.cylinder, p.head, p.id, p.size_code, p.offset), std::make_tuple(c, h, id, size, offset))
        << lba;
}

/**
 * The 3.68 MB format, as OS/2's XDFCOPY 1.4 works its cylinder 0 out and XDFLOPPY.FLT's table has it: 37 sectors a
 * head, the root directory over both, and the rest from head 1's 89h to its last sector, A5h.
 */
TEST(Xdf, KnownPlacesOf35ExtraHighDensity)
{
    const xdf_format *f = Format(46);

    auto Is = [&](uint32_t lba, bool image, xdf_kind kind, int c, int h, int id, int size, int offset)
    { ExpectPlace(f, lba, image, kind, c, h, id, size, offset); };

    Is(0x00, false, XDF_SECTOR, 0, 0, 0x81, 2, 0);  // The boot sector.
    Is(0x16, false, XDF_SECTOR, 0, 0, 0x97, 2, 0);  // The first FAT's last sector.
    Is(0x17, false, XDF_COPY, 0, 0, 0x82, 2, 0);    // The second FAT, read from the first.
    Is(0x2C, false, XDF_COPY, 0, 0, 0x97, 2, 0);
    Is(0x2D, false, XDF_SECTOR, 0, 0, 0x98, 2, 0);  // The root directory: head 0's last six sectors,
    Is(0x32, false, XDF_SECTOR, 0, 0, 0x9D, 2, 0);
    Is(0x33, false, XDF_SECTOR, 0, 1, 0x81, 2, 0);  // and head 1's first eight.
    Is(0x3A, false, XDF_SECTOR, 0, 1, 0x88, 2, 0);
    Is(0x3B, false, XDF_NONE, 0, 0, 0, 0, 0);  // Clusters 2 to 5.
    Is(0x3E, false, XDF_NONE, 0, 0, 0, 0, 0);
    Is(0x3F, false, XDF_SECTOR, 0, 1, 0x89, 2, 0);
    Is(0x5B, false, XDF_SECTOR, 0, 1, 0xA5, 2, 0);  // The head's last sector.
    Is(0x17, true, XDF_SECTOR, 0, 0, 0x01, 2, 0);   // The image file's standard sectors.
    Is(0x1E, true, XDF_SECTOR, 0, 0, 0x08, 2, 0);
    Is(0x1F, true, XDF_COPY, 0, 0, 0x8A, 2, 0);
    Is(0x3B, true, XDF_COPY, 0, 0, 0x04, 2, 0);
    Is(0x3E, true, XDF_COPY, 0, 0, 0x07, 2, 0);
    Is(92, false, XDF_SECTOR, 1, 0, 0x83, 3, 0);  // Cylinder 1: head 0's 1, 2, 4 and 16 KB sectors,
    Is(94, false, XDF_SECTOR, 1, 0, 0x84, 4, 0);
    Is(98, false, XDF_SECTOR, 1, 0, 0x85, 5, 0);
    Is(106, false, XDF_SECTOR, 1, 0, 0x87, 7, 0);
    Is(137, false, XDF_SECTOR, 1, 0, 0x87, 7, 15872);
    Is(138, false, XDF_SECTOR, 1, 1, 0x83, 3, 0);  // and head 1's.
    Is(183, false, XDF_SECTOR, 1, 1, 0x87, 7, 15872);
}

/** XDFLOPPY.FLT's table of the 3.68 MB format's cylinder 0: (first logical sector, count, head, first ID). */
TEST(Xdf, ExtraHighDensityAgreesWithOs2Driver)
{
    const xdf_format *f = Format(46);

    const struct
    {
        int first, count, head, id;
    } runs[] = {
        {0x00, 23, 0, 0x81},
        {0x17, 22, 0, 0x82},
        {0x2D,  6, 0, 0x98},
        {0x33,  7, 1, 0x81},
        {0x3F, 29, 1, 0x89}
    };

    for(auto &run : runs)
        for(int i = 0; i < run.count; i++)
        {
            xdf_place p = Locate(f, (uint32_t)(run.first + i), false);

            EXPECT_NE(p.kind, XDF_NONE) << run.first + i;
            EXPECT_EQ(std::make_pair((int)p.head, (int)p.id), std::make_pair(run.head, run.id + i)) << run.first + i;
        }

    // The driver's hole is a sector early, 3Ah to 3Dh, over the root directory's last sector, and it gives 88h to
    // cluster 5: DOS64 follows XDFCOPY and the boot sector there, which is every sector but that one the same.
    EXPECT_EQ(Locate(f, 0x3A, false).id, 0x88);
    EXPECT_EQ(Locate(f, 0x3E, false).kind, XDF_NONE);
}

TEST(Xdf, KnownPlacesOf35)
{
    const xdf_format *f = Format(23);

    auto Is = [&](uint32_t lba, bool image, xdf_kind kind, int c, int h, int id, int size, int offset)
    { ExpectPlace(f, lba, image, kind, c, h, id, size, offset); };

    Is(0, false, XDF_SECTOR, 0, 0, 0x81, 2, 0);   // The boot sector.
    Is(11, false, XDF_SECTOR, 0, 1, 0x81, 2, 0);  // The first FAT's last sector.
    Is(12, false, XDF_COPY, 0, 0, 0x82, 2, 0);    // The second FAT, read from the first.
    Is(22, false, XDF_COPY, 0, 1, 0x81, 2, 0);
    Is(23, false, XDF_SECTOR, 0, 1, 0x82, 2, 0);  // The root directory.
    Is(37, false, XDF_NONE, 0, 0, 0, 0, 0);       // Cluster 2.
    Is(42, false, XDF_SECTOR, 0, 1, 0x90, 2, 0);
    Is(12, true, XDF_SECTOR, 0, 0, 0x01, 2, 0);  // The image file's standard sectors.
    Is(20, true, XDF_COPY, 0, 0, 0x8A, 2, 0);
    Is(37, true, XDF_COPY, 0, 0, 0x04, 2, 0);
    Is(46, false, XDF_SECTOR, 1, 0, 0x83, 3, 0);  // Cylinder 1: a 1 KB sector,
    Is(52, false, XDF_SECTOR, 1, 1, 0x86, 6, 0);  // an 8 KB one on the other head,
    Is(67, false, XDF_SECTOR, 1, 1, 0x86, 6, 7680);
    Is(68, false, XDF_SECTOR, 1, 0, 0x82, 2, 0);
    Is(69, false, XDF_SECTOR, 1, 1, 0x82, 2, 0);  // logical head 1,
    Is(70, false, XDF_SECTOR, 1, 0, 0x86, 6, 0);
    Is(91, false, XDF_SECTOR, 1, 1, 0x83, 3, 512);
}

/** fdutils' xdfcopy's own table: each format's sectors past cylinder 0, head and size code in logical order. */
const std::map<int, std::vector<std::pair<int, int>>> fdutils_tracks = {
    {19,                 {{0, 3}, {0, 6}, {1, 2}, {0, 2}, {1, 6}, {1, 3}}},
    {23, {{0, 3}, {0, 4}, {1, 6}, {0, 2}, {1, 2}, {0, 6}, {1, 4}, {1, 3}}},
};

/** fdutils' xdfcopy's image of cylinder 0: (head, ID) for each logical sector. */
std::vector<std::pair<int, int>> FdutilsCylinder0(const xdf_format *f)
{
    std::vector<std::pair<int, int>> out;
    int                              limit = f->drive_sectors + 1 - 8;

    auto Main = [&](int sector, int count)
    {
        for(int s = sector; s < sector + count; s++)
            out.push_back(s < limit ? std::make_pair(0, 0x81 + s) : std::make_pair(1, 0x81 + s - limit));
    };
    auto Standard = [&](int sector, int count)
    {
        for(int s = sector; s < sector + count; s++) out.push_back({0, s + 1});
    };

    int fat = f->fat_sectors, root = 14;

    Main(0, 1 + fat);
    Standard(0, 8);
    Main(9, fat - 8);
    Main(1 + fat, root);
    Standard(3, 5);
    Main(1 + fat + root, f->sectors * 2 - root - 2 * fat - 6);
    return out;
}

TEST(Xdf, ImagesAgreeWithFdutils)
{
    for(int sectors : {19, 23})
    {
        const xdf_format *f  = Format(sectors);
        auto              c0 = FdutilsCylinder0(f);

        ASSERT_EQ(c0.size(), 2u * sectors);

        for(int i = 0; i < 2 * sectors; i++)
        {
            xdf_place p = Locate(f, (uint32_t)i, true);

            EXPECT_EQ(std::make_pair((int)p.head, (int)p.id), c0[(size_t)i]) << sectors << " " << i;
        }

        // Past cylinder 0: the sectors in turn, each as many logical sectors as it holds.
        uint32_t lba = 2u * sectors;

        for(auto [head, size] : fdutils_tracks.at(sectors))
            for(int k = 0; k < (128 << size) / 512; k++, lba++)
            {
                xdf_place p = Locate(f, lba, true);

                EXPECT_EQ(std::make_tuple((int)p.head, (int)p.id, (int)p.size_code, (int)p.offset),
                          std::make_tuple(head, 0x80 | size, size, k * 512))
                    << sectors << " " << lba;
            }
    }
}

TEST(Xdf, EverySectorOnceInAnImage)
{
    for(int sectors : {19, 23, 46})
    {
        const xdf_format               *f        = Format(sectors);
        std::map<Sector, int>           physical = Physical(f);
        std::map<Sector, std::set<int>> covered;

        for(uint32_t lba = 0; lba < xdf_total(f); lba++)
        {
            xdf_place p = Locate(f, lba, true);
            Sector    s{p.cylinder, p.head, p.id};

            ASSERT_NE(p.kind, XDF_NONE) << lba;
            ASSERT_TRUE(physical.count(s)) << sectors << " " << lba;

            if(p.kind == XDF_SECTOR) EXPECT_TRUE(covered[s].insert(p.offset).second) << lba;
        }

        // An image holds all of each sector that has data, once.
        for(auto &[s, size] : physical)
            EXPECT_EQ(covered[s].size(), (size_t)size / 512)
                << sectors << " " << std::get<0>(s) << "/" << std::get<1>(s) << "/" << std::get<2>(s);
    }
}

TEST(Xdf, TheDiskViewLeavesOnlyTheStandardSectors)
{
    for(int sectors : {19, 23, 46})
    {
        const xdf_format     *f        = Format(sectors);
        std::map<Sector, int> physical = Physical(f);
        std::set<Sector>      seen;
        int                   none = 0;

        for(uint32_t lba = 0; lba < xdf_total(f); lba++)
        {
            xdf_place p = Locate(f, lba, false);

            if(p.kind == XDF_NONE)
            {
                none++;
                continue;
            }

            Sector s{p.cylinder, p.head, p.id};

            ASSERT_TRUE(physical.count(s)) << lba;
            EXPECT_GE(p.id, 0x81) << lba;
            seen.insert(s);
        }

        EXPECT_EQ(none, sectors == 46 ? 4 : 5);
        EXPECT_EQ(seen.size() + 8, physical.size()) << sectors;
    }
}

TEST(Xdf, TrackFormats)
{
    for(int sectors : {19, 23, 46})
    {
        const xdf_format *f = Format(sectors);
        uint8_t           ids[XDF_MAX_SLOTS * 4];
        xdf_track_format  command;
        xdf_sector        list[XDF_MAX_TRACK];

        for(int c = 0; c < XDF_CYLINDERS; c++)
            for(int h = 0; h < XDF_HEADS; h++)
            {
                size_t           count = xdf_format_track(f, (uint8_t)c, (uint8_t)h, ids, &command);
                size_t           n     = xdf_track_sectors(f, (uint8_t)c, (uint8_t)h, list, XDF_MAX_TRACK);
                std::set<Sector> formatted, wanted;

                ASSERT_EQ(count, command.sectors);
                EXPECT_EQ(command.fill, XDF_FILL);

                for(size_t i = 0; i < count; i++)
                {
                    EXPECT_EQ(ids[i * 4], c);
                    EXPECT_EQ(ids[i * 4 + 1], h);

                    // The small sectors numbered 0 only make room for the big ones.
                    if(ids[i * 4 + 2]) EXPECT_TRUE(formatted.insert({ids[i * 4 + 2], ids[i * 4 + 3], 0}).second);
                }

                for(size_t i = 0; i < n; i++) wanted.insert({list[i].id, list[i].size_code, 0});

                EXPECT_EQ(formatted, wanted) << sectors << " " << c << "/" << h;
                EXPECT_EQ(command.size_code, c ? 0 : 2);
                EXPECT_EQ(command.gap, c ? f->gap : f->gap_cylinder0);
                ASSERT_LE(count, (size_t)XDF_MAX_SLOTS);
                ASSERT_LE(n, (size_t)XDF_MAX_TRACK);
            }
    }
}

/**
 * A track's sectors fit it and do not run into each other: each big sector ends before the slot where the next
 * begins, the last going round the track past the index. A slot is a 128-byte sector with its ID field, the 22-byte
 * GAP2 of high density and GAP3: with extra-high density's GAP2 of 41 bytes the 3.68 MB format's 117 slots would not
 * fit a track, which is why it is recorded with the short one.
 */
TEST(Xdf, BigSectorsFitBetweenTheirSlots)
{
    // Bytes a track holds at 300 rpm, or 360 rpm for 5.25"; 146 of them come before the first sector.
    const std::map<int, int> track = {
        {19, 10416},
        {23, 12500},
        {46, 25000}
    };

    for(int sectors : {19, 23, 46})
    {
        const xdf_format *f = Format(sectors);
        uint8_t           ids[XDF_MAX_SLOTS * 4];
        xdf_track_format  command;
        const int         id_field = 12 + 4 + 4 + 2, data_overhead = 22 + 12 + 4 + 2;

        for(int c = 1; c < XDF_CYLINDERS; c++)
            for(int h = 0; h < XDF_HEADS; h++)
            {
                size_t count = xdf_format_track(f, (uint8_t)c, (uint8_t)h, ids, &command);
                int    slot  = id_field + data_overhead + 128 + command.gap;
                int    round = (int)count * slot;

                EXPECT_LE(round, track.at(sectors) - 146) << sectors;

                std::vector<std::pair<int, int>> big;  // Where each begins, and the bytes it takes.

                for(size_t i = 0; i < count; i++)
                    if(ids[i * 4 + 2])
                        big.push_back({(int)i * slot, id_field + data_overhead + (128 << ids[i * 4 + 3])});

                std::sort(big.begin(), big.end());

                for(size_t i = 0; i < big.size(); i++)
                {
                    int next = i + 1 < big.size() ? big[i + 1].first : big[0].first + track.at(sectors);

                    EXPECT_LE(big[i].first + big[i].second, next) << sectors << " " << c << "/" << h << " " << i;
                }
            }
    }
}

}  // namespace