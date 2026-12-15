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
 * @file iso9660_tests.cpp
 * @brief Unit tests for the ISO9660 driver, reading images made by xorriso.
 */

#include <map>
#include <set>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "image.h"

namespace
{

/** The images are read as CDs, with 2048-byte sectors, and as disk image files, with 512-byte ones. */
class IsoRead : public ::testing::TestWithParam<uint32_t>
{
protected:
    Image      image;
    fs_volume *volume = nullptr;

    void SetUp() override
    {
        std::string path = image_path("plain.iso");

        if(path.empty()) GTEST_SKIP() << "test images were not built (xorriso is needed)";

        ASSERT_TRUE(image.load(path));
        image.sector_size = GetParam();

        fs_device device = image.device(true);

        ASSERT_EQ(fs_iso9660_driver.mount(&device, &volume), FS_OK);
    }

    void TearDown() override
    {
        if(volume) fs_unmount(volume);
    }

    std::string read_file(const char *path)
    {
        fs_entry entry;
        fs_file *file;
        size_t   done;

        if(fs_walk(volume, path, &entry) != FS_OK) return "<not found>";

        std::string data(entry.size, '\0');

        EXPECT_EQ(volume->driver->file_open(volume, &entry, &file), FS_OK);
        EXPECT_EQ(volume->driver->file_read(file, 0, data.data(), data.size(), &done), FS_OK);
        EXPECT_EQ(done, data.size());
        volume->driver->file_close(file);

        return data;
    }

    std::vector<fs_entry> list(const char *path)
    {
        fs_entry              directory, entry;
        fs_dir               *dir;
        std::vector<fs_entry> entries;

        EXPECT_EQ(fs_walk(volume, path, &directory), FS_OK);
        EXPECT_EQ(volume->driver->dir_open(volume, &directory, &dir), FS_OK);

        fs_status status;

        while((status = volume->driver->dir_read(dir, &entry)) == FS_OK) entries.push_back(entry);

        EXPECT_EQ(status, FS_END);
        volume->driver->dir_close(dir);

        return entries;
    }
};

}  // namespace

TEST_P(IsoRead, VolumeInformation)
{
    fs_volume_info info;

    ASSERT_EQ(volume->driver->info(volume, &info), FS_OK);
    EXPECT_STREQ(info.type, "ISO9660");
    EXPECT_STREQ(info.label, "DOS64CD");
    EXPECT_EQ(info.cluster_size, 2048u);
    EXPECT_EQ(info.free_clusters, 0u);
    EXPECT_EQ(info.clusters * 2048, image.bytes.size());

    // The serial number sums every fourth byte of the primary volume descriptor.
    uint8_t sum[4] = {};

    for(size_t i = 0; i < 2048; i++) sum[i % 4] += image.bytes[16 * 2048 + i];

    EXPECT_EQ(info.serial, (uint32_t)sum[0] << 24 | sum[1] << 16 | sum[2] << 8 | sum[3]);
}

TEST_P(IsoRead, RootDirectory)
{
    std::set<std::string> names;

    for(const fs_entry &entry : list("\\"))
    {
        names.insert(entry.name);
        EXPECT_TRUE(entry.attributes & FS_ATTR_READ_ONLY) << entry.name;
        EXPECT_EQ(entry.modified.year >= 2026, true) << entry.name;
    }

    EXPECT_FALSE(names.count(".") || names.count("..")) << "the root shows no \".\" and \"..\"";

    for(const char *name : {"README.TXT", "BIG.BIN", "LONG_FIL.TXT", "DIR1", "MANY"})
        EXPECT_TRUE(names.count(name)) << name;

    for(const std::string &name : names) EXPECT_EQ(name.find(';'), std::string::npos) << name;
}

TEST_P(IsoRead, Files)
{
    EXPECT_EQ(read_file("\\readme.txt"), "Hello from DOS64\r\n");
    EXPECT_EQ(read_file("\\LONG_FIL.TXT"), "A file with a long name.\r\n");
    EXPECT_EQ(read_file("\\DIR1\\NESTED_D\\DEEP.TXT"), "Deep inside.\r\n");
    EXPECT_EQ(read_file("\\DIR1\\NESTED_D\\..\\..\\README.TXT"), "Hello from DOS64\r\n");
    EXPECT_EQ(read_file("\\MISSING.TXT"), "<not found>");

    std::string big = read_file("\\BIG.BIN");

    ASSERT_EQ(big.size(), 300000u);

    for(size_t i = 0; i < big.size(); i++)
        if((uint8_t)big[i] != (i * 7) % 251) FAIL() << "BIG.BIN differs at " << i;
}

TEST_P(IsoRead, ReadsAtAnyOffset)
{
    fs_entry entry;
    fs_file *file;
    size_t   done;
    uint8_t  buffer[5000];

    ASSERT_EQ(fs_walk(volume, "\\BIG.BIN", &entry), FS_OK);
    ASSERT_EQ(volume->driver->file_open(volume, &entry, &file), FS_OK);

    for(uint64_t offset : {0ull, 1ull, 2047ull, 2048ull, 4095ull, 123457ull, 299999ull, 300000ull, 400000ull})
    {
        ASSERT_EQ(volume->driver->file_read(file, offset, buffer, sizeof(buffer), &done), FS_OK);
        EXPECT_EQ(done, offset >= 300000 ? 0 : std::min<uint64_t>(sizeof(buffer), 300000 - offset)) << offset;

        for(size_t i = 0; i < done; i++)
            if(buffer[i] != ((offset + i) * 7) % 251) FAIL() << "offset " << offset << " + " << i;
    }

    volume->driver->file_close(file);
}

TEST_P(IsoRead, MultiExtentFiles)
{
    fs_entry entry;
    fs_file *file;
    size_t   done;
    uint8_t  buffer[3000];

    // One entry for the three records.
    int seen = 0;

    for(const fs_entry &e : list("\\"))
        if(std::string(e.name) == "ZMULTI.BIN") seen++;

    EXPECT_EQ(seen, 1);

    std::string data = read_file("\\ZMULTI.BIN");

    ASSERT_EQ(data.size(), 10000u);

    for(size_t i = 0; i < data.size(); i++)
        if((uint8_t)data[i] != (i * 11) % 253) FAIL() << "ZMULTI.BIN differs at " << i;

    // Reads that cross from one extent to the next.
    ASSERT_EQ(fs_walk(volume, "\\ZMULTI.BIN", &entry), FS_OK);
    ASSERT_EQ(volume->driver->file_open(volume, &entry, &file), FS_OK);

    for(uint64_t offset : {3000ull, 4095ull, 8000ull, 9999ull})
    {
        ASSERT_EQ(volume->driver->file_read(file, offset, buffer, sizeof(buffer), &done), FS_OK);
        EXPECT_EQ(done, std::min<uint64_t>(sizeof(buffer), 10000 - offset));

        for(size_t i = 0; i < done; i++)
            if(buffer[i] != ((offset + i) * 11) % 253) FAIL() << "offset " << offset << " + " << i;
    }

    volume->driver->file_close(file);
}

TEST_P(IsoRead, DirectoriesSpanningBlocks)
{
    auto entries = list("\\MANY");

    EXPECT_EQ(entries.size(), 152u) << "150 files, \".\" and \"..\"";

    for(const fs_entry &entry : entries)
        if(entry.name[0] != '.') EXPECT_EQ(entry.size, 3u) << entry.name;
}

TEST_P(IsoRead, ReadOnly)
{
    EXPECT_EQ(volume->driver->create, nullptr);
    EXPECT_EQ(volume->driver->file_write, nullptr);
    EXPECT_EQ(volume->driver->remove, nullptr);
}

INSTANTIATE_TEST_SUITE_P(SectorSizes, IsoRead, ::testing::Values(2048u, 512u));

/** An image with long names and the short names its files get. */
struct LongNameImage
{
    const char *image;
    const char *long_file;  ///< "Long File Name.txt"
    const char *unicode;    ///< "naïve café.txt"
    const char *nested;     ///< "Nested Directory"
};

/** An image with long names, opened as a CD. */
class IsoLongNames : public ::testing::TestWithParam<LongNameImage>
{
protected:
    Image      image;
    fs_volume *volume = nullptr;

    void SetUp() override
    {
        std::string path = image_path(GetParam().image);

        if(path.empty()) GTEST_SKIP() << "test images were not built (xorriso is needed)";

        ASSERT_TRUE(image.load(path));
        image.sector_size = 2048;

        fs_device device = image.device(true);

        ASSERT_EQ(fs_iso9660_driver.mount(&device, &volume), FS_OK);
    }

    void TearDown() override
    {
        if(volume) fs_unmount(volume);
    }

    std::string read_file(const char *path)
    {
        fs_entry entry;
        fs_file *file;
        size_t   done;

        if(fs_walk(volume, path, &entry) != FS_OK) return "<not found>";

        std::string data(entry.size, '\0');

        EXPECT_EQ(volume->driver->file_open(volume, &entry, &file), FS_OK);
        EXPECT_EQ(volume->driver->file_read(file, 0, data.data(), data.size(), &done), FS_OK);
        volume->driver->file_close(file);

        return data;
    }

    /** Long name to short name, for every entry of a directory. */
    std::map<std::string, std::string> names(const char *path)
    {
        fs_entry                           directory, entry;
        fs_dir                            *dir;
        std::map<std::string, std::string> found;

        EXPECT_EQ(fs_walk(volume, path, &directory), FS_OK);
        EXPECT_EQ(volume->driver->dir_open(volume, &directory, &dir), FS_OK);

        while(volume->driver->dir_read(dir, &entry) == FS_OK) found[entry.name] = entry.short_name;

        volume->driver->dir_close(dir);

        return found;
    }
};

TEST_P(IsoLongNames, Names)
{
    auto root = names("\\");

    EXPECT_EQ(root["README.TXT"], "README.TXT");
    EXPECT_EQ(root["Long File Name.txt"], GetParam().long_file);
    EXPECT_EQ(root["naïve café.txt"], GetParam().unicode);
    EXPECT_EQ(root["DIR1"], "DIR1");
    EXPECT_EQ(root["many"], "MANY");
    EXPECT_EQ(root.count("BIG.BIN"), 1u);

    fs_volume_info info;

    ASSERT_EQ(volume->driver->info(volume, &info), FS_OK);
    EXPECT_STREQ(info.label, "DOS64CD");
}

TEST_P(IsoLongNames, FilesByLongAndShortNames)
{
    EXPECT_EQ(read_file("\\Long File Name.txt"), "A file with a long name.\r\n");
    EXPECT_EQ(read_file("\\NAÏVE CAFÉ.TXT"), "Unicode name\r\n");
    EXPECT_EQ(read_file("\\DIR1\\Nested Directory\\deep.txt"), "Deep inside.\r\n");
    EXPECT_EQ(read_file(("\\DIR1\\" + std::string(GetParam().nested) + "\\DEEP.TXT").c_str()), "Deep inside.\r\n");
    EXPECT_EQ(read_file(("\\" + std::string(GetParam().long_file)).c_str()), "A file with a long name.\r\n");
}

TEST_P(IsoLongNames, AliasesAreUnique)
{
    auto                  many = names("\\many");
    std::set<std::string> shorts;

    EXPECT_EQ(many.size(), 152u);

    for(const auto &[name, short_name] : many)
        if(name[0] != '.') EXPECT_TRUE(shorts.insert(short_name).second) << name << " -> " << short_name;

    EXPECT_EQ(read_file("\\many\\file number 149.txt"), "149");
}

// Joliet aliases are made from the long names, as on FAT; under Rock Ridge the ISO9660 names are the short names.
// cp437 has no upper case Ï.
INSTANTIATE_TEST_SUITE_P(Images, IsoLongNames,
                         ::testing::Values(LongNameImage{"joliet.iso", "LONGFI~1.TXT", "NAïVEC~1.TXT", "NESTED~1"},
                                           LongNameImage{"rockridge.iso", "LONG_FIL.TXT", "NA_VE_CA.TXT", "NESTED_D"}),
                         [](const auto &info) { return std::string(info.param.image).substr(0, 6); });

TEST(IsoRockRidge, RelocatedDirectories)
{
    Image      image;
    fs_volume *volume;
    fs_entry   entry, bottom;

    std::string path = image_path("rockridge.iso");

    if(path.empty()) GTEST_SKIP();

    ASSERT_TRUE(image.load(path));
    image.sector_size = 2048;

    fs_device device = image.device(true);

    ASSERT_EQ(fs_iso9660_driver.mount(&device, &volume), FS_OK);

    // Directory 7 moved to RR_MOVED; a child link takes its place and a parent link leads back.
    ASSERT_EQ(fs_walk(volume, "\\Deep Tree\\Level 1\\2\\3\\4\\5\\6\\7\\8\\9\\10\\bottom.txt", &bottom), FS_OK);
    EXPECT_EQ(bottom.size, 16u);
    ASSERT_EQ(fs_walk(volume, "\\Deep Tree\\Level 1\\2\\3\\4\\5\\6\\7", &entry), FS_OK);
    EXPECT_TRUE(entry.attributes & FS_ATTR_DIRECTORY);
    ASSERT_EQ(fs_walk(volume, "\\Deep Tree\\Level 1\\2\\3\\4\\5\\6\\7\\..\\7\\8", &entry), FS_OK);

    // Rock Ridge readers do not show the relocation directory, which xorriso marks as relocated too.
    EXPECT_EQ(fs_walk(volume, "\\RR_MOVED", &entry), FS_NOT_FOUND);

    fs_unmount(volume);
}

TEST(IsoMount, OtherFilesystemsAreRefused)
{
    Image      fat, iso;
    fs_volume *volume;

    std::string fat_path = image_path("fat12.img"), iso_path = image_path("plain.iso");

    if(fat_path.empty() || iso_path.empty()) GTEST_SKIP();

    ASSERT_TRUE(fat.load(fat_path));
    ASSERT_TRUE(iso.load(iso_path));

    fs_device fat_device = fat.device(), iso_device = iso.device();

    EXPECT_EQ(fs_iso9660_driver.mount(&fat_device, &volume), FS_NOT_FS);
    EXPECT_EQ(fs_fat_driver.mount(&iso_device, &volume), FS_NOT_FS);

    // A sector size that does not divide the logical block size.
    iso.sector_size = 4096;
    iso_device      = iso.device();
    EXPECT_EQ(fs_iso9660_driver.mount(&iso_device, &volume), FS_NOT_FS);
}