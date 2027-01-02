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
 * @file xdfvolume_tests.cpp
 * @brief Unit tests for FORMAT's XDF volumes: the volume of each format mounts as the FAT12 volume XDF's programs know,
 *        with the clusters that have no sector marked bad, and its image puts every sector of the diskette in place.
 */

#include <algorithm>
#include <map>
#include <tuple>
#include <vector>

#include <gtest/gtest.h>

#include <floppy/xdf.h>
#include <fs/fs.h>

#include "image.h"
#include "xdfvolume.h"

namespace
{

const xdf_format *Format(int sectors)
{
    for(size_t i = 0; const xdf_format *f = xdf_format_at(i); i++)
        if(f->sectors == sectors) return f;

    return nullptr;
}

/** A volume of a format, built with a label. */
struct Volume
{
    const xdf_format *format;
    Image             image;
    bool              built;

    explicit Volume(int sectors, const char *label = "WORK") : format(Format(sectors))
    {
        image.bytes.assign((size_t)xdf_total(format) * 512, 0xF6);
        built = xdf_volume_build(format, label, nls_codepage_find(437), Image::now, image.bytes.data());
    }

    fs_volume_info Mounted()
    {
        fs_device      device = image.device();
        fs_volume     *volume = nullptr;
        fs_volume_info info{};

        EXPECT_EQ(fs_fat_driver.mount(&device, &volume), FS_OK);

        if(volume)
        {
            volume->driver->info(volume, &info);
            fs_unmount(volume);
        }

        return info;
    }

    uint32_t word(size_t offset) const { return image.bytes[offset] | image.bytes[offset + 1] << 8; }
};

TEST(XdfVolume, EachFormatIsTheVolumeXdfKnows)
{
    // Sectors a track: sectors of a FAT, of an allocation unit, allocation units, and those with no sector.
    const std::map<int, std::tuple<int, int, int, int>> formats = {
        {19,        {9, 1, 3040 - 33, 5}},
        {23,       {11, 1, 3680 - 37, 5}},
        {46, {22, 2, (7360 - 59) / 2, 2}}
    };

    for(auto &[sectors, wanted] : formats)
    {
        auto [fat, per, clusters, none] = wanted;
        Volume v(sectors);

        ASSERT_TRUE(v.built) << sectors;
        EXPECT_EQ(xdf_format_of(v.image.bytes.data()), v.format);
        EXPECT_EQ(v.word(11), 512u);
        EXPECT_EQ(v.image.bytes[13], per) << sectors;
        EXPECT_EQ(v.word(17), 224u);
        EXPECT_EQ(v.word(19), xdf_total(v.format));
        EXPECT_EQ(v.image.bytes[21], 0xF9);
        EXPECT_EQ(v.word(22), (uint32_t)fat) << sectors;
        EXPECT_EQ(v.word(24), (uint32_t)sectors);
        EXPECT_EQ(v.word(26), 2u);
        EXPECT_EQ(v.image.bytes[36], 0x00) << "drive number";

        fs_volume_info info = v.Mounted();

        EXPECT_STREQ(info.type, "FAT12") << sectors;
        EXPECT_STREQ(info.label, "WORK");
        EXPECT_EQ(info.clusters, (uint32_t)clusters) << sectors;
        EXPECT_EQ(info.free_clusters, (uint32_t)(clusters - none)) << sectors;

        xdf_volume_info mine;

        xdf_volume_get_info(v.format, v.image.bytes.data(), &mine);
        EXPECT_EQ(mine.cluster_size, (uint32_t)per * 512);
        EXPECT_EQ(mine.clusters, (uint32_t)clusters);
        EXPECT_EQ(mine.bad, (uint32_t)none);
        EXPECT_EQ(mine.serial, info.serial);
    }
}

TEST(XdfVolume, SectorsThatDoNotReadBackAreMarked)
{
    Volume         v(23);
    const uint64_t bad[] = {46 + 2, 46 + 3, 3679};  // A 1 KB sector of cylinder 1, and the disk's last sector.

    ASSERT_TRUE(v.built);
    EXPECT_TRUE(xdf_volume_mark_bad(v.format, v.image.bytes.data(), bad, 3));
    EXPECT_EQ(v.Mounted().free_clusters, 3680u - 37 - 5 - 3);

    xdf_volume_info info;

    xdf_volume_get_info(v.format, v.image.bytes.data(), &info);
    EXPECT_EQ(info.bad, 8u);

    // Nothing stands in for the root directory.
    const uint64_t root[] = {23};

    EXPECT_FALSE(xdf_volume_mark_bad(v.format, v.image.bytes.data(), root, 1));
}

TEST(XdfVolume, WithoutALabel)
{
    Volume v(19, nullptr);

    ASSERT_TRUE(v.built);
    EXPECT_STREQ(v.Mounted().label, "");
}

/** The image, written to a diskette's sectors as lib/floppy places them, reads through XDF's view as the volume. */
TEST(XdfVolume, TheImagePutsTheVolumeOnTheDiskette)
{
    for(int sectors : {19, 23, 46})
    {
        Volume v(sectors);

        ASSERT_TRUE(v.built);

        const xdf_format    *f = v.format;
        std::vector<uint8_t> image((size_t)xdf_total(f) * 512);

        ASSERT_TRUE(xdf_volume_image(f, v.image.bytes.data(), nls_codepage_find(437), Image::now, image.data()));

        // The diskette: each sector by cylinder, head and ID.
        std::map<std::tuple<int, int, int>, std::vector<uint8_t>> disk;

        for(uint32_t lba = 0; lba < xdf_total(f); lba++)
        {
            xdf_place p;

            ASSERT_TRUE(xdf_locate(f, lba, true, &p));

            if(p.kind != XDF_SECTOR) continue;

            auto &sector = disk[{p.cylinder, p.head, p.id}];

            sector.resize((size_t)128 << p.size_code);
            std::copy_n(&image[(size_t)lba * 512], 512, &sector[p.offset]);
        }

        // XDF's view of it.
        Image seen;

        seen.bytes.assign((size_t)xdf_total(f) * 512, 0);

        for(uint32_t lba = 0; lba < xdf_total(f); lba++)
        {
            xdf_place p;

            ASSERT_TRUE(xdf_locate(f, lba, false, &p));

            if(p.kind == XDF_NONE) continue;

            ASSERT_TRUE(disk.count({p.cylinder, p.head, p.id})) << sectors << " " << lba;
            std::copy_n(&disk[{p.cylinder, p.head, p.id}][p.offset], 512, &seen.bytes[(size_t)lba * 512]);
        }

        EXPECT_EQ(seen.bytes, v.image.bytes) << sectors;

        // The standard sectors are a little volume of their own, which other systems see.
        Image little;

        for(int id = 1; id <= XDF_VOLUME_STANDARD; id++)
        {
            ASSERT_TRUE(disk.count({0, 0, id}));
            little.bytes.insert(little.bytes.end(), disk[{0, 0, id}].begin(), disk[{0, 0, id}].end());
        }

        fs_device  device = little.device();
        fs_volume *volume = nullptr;

        ASSERT_EQ(fs_fat_driver.mount(&device, &volume), FS_OK);

        fs_volume_info info{};

        volume->driver->info(volume, &info);
        fs_unmount(volume);
        EXPECT_STREQ(info.type, "FAT12");
        EXPECT_STREQ(info.label, "XDF");
        EXPECT_EQ(info.clusters, 4u);
        EXPECT_EQ(little.bytes[21], 0xF9);
        EXPECT_EQ(little.bytes[24], 8);
        EXPECT_EQ(little.bytes[26], 1);
    }
}

}  // namespace