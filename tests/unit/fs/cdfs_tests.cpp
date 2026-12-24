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
 * @file cdfs_tests.cpp
 * @brief Unit tests for the CD filesystem's High Sierra and CD-i reading, on images cdimage.h writes.
 */

#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "cdimage.h"
#include "image.h"

namespace
{

std::string pattern(size_t size, unsigned seed)
{
    std::string data(size, '\0');

    for(size_t i = 0; i < size; i++) data[i] = (char)((i * 7 + seed + i / 2048) & 0xFF);

    return data;
}

/** The tree both formats are tested with; @p cdi names it as CD-i does, without versions. */
CdNode sample_tree(bool cdi)
{
    std::string v = cdi ? "" : ";1";
    CdNode      root;

    root.children.push_back({"README.TXT" + v, false, false, false, "Hello from an old CD.\r\n", {}});
    root.children.push_back({"BIG.BIN" + v, false, false, false, pattern(5000, 3), {}});
    root.children.push_back({"SECRET.DAT" + v, false, true, false, "hidden", {}});

    CdNode sub{"SUBDIR", true, false, false, "", {}};

    sub.children.push_back({"NESTED.TXT" + v, false, false, false, "nested", {}});

    CdNode deeper{"DEEPER", true, false, false, "", {}};

    deeper.children.push_back({"EMPTY.TXT" + v, false, false, false, "", {}});
    sub.children.push_back(deeper);
    root.children.push_back(sub);

    if(cdi)
    {
        root.children.push_back({"Track01.cdda", false, false, true, std::string(4096, '\0'), {}});
        root.children.push_back({"caf\xE9.txt", false, false, false, "latin-1", {}});
    }

    return root;
}

struct Param
{
    CdImageWriter::Format format;
    uint32_t              sector_size;
};

class CdRead : public ::testing::TestWithParam<Param>
{
protected:
    Image      image;
    fs_volume *volume = nullptr;

    bool cdi() const { return GetParam().format == CdImageWriter::Cdi; }

    void SetUp() override
    {
        CdImageWriter writer(GetParam().format);
        CdNode        tree = sample_tree(cdi());

        image.bytes       = writer.write(tree);
        image.sector_size = GetParam().sector_size;

        fs_device device = image.device(true);

        ASSERT_EQ(fs_iso9660_driver.mount(&device, &volume), FS_OK);
    }

    void TearDown() override
    {
        if(volume) fs_unmount(volume);
    }

    std::string read_file(const char *path, uint64_t offset = 0, size_t length = SIZE_MAX)
    {
        fs_entry entry;
        fs_file *file;
        size_t   done;

        if(fs_walk(volume, path, &entry) != FS_OK) return "<not found>";

        if(length == SIZE_MAX) length = (size_t)entry.size;

        std::string data(length, '\0');

        EXPECT_EQ(volume->driver->file_open(volume, &entry, &file), FS_OK);
        EXPECT_EQ(volume->driver->file_read(file, offset, data.data(), data.size(), &done), FS_OK);
        volume->driver->file_close(file);
        data.resize(done);

        return data;
    }

    std::map<std::string, fs_entry> list(const char *path)
    {
        fs_entry                        directory, entry;
        fs_dir                         *dir;
        std::map<std::string, fs_entry> entries;

        EXPECT_EQ(fs_walk(volume, path, &directory), FS_OK);
        EXPECT_EQ(volume->driver->dir_open(volume, &directory, &dir), FS_OK);

        fs_status status;

        while((status = volume->driver->dir_read(dir, &entry)) == FS_OK) entries[entry.name] = entry;

        EXPECT_EQ(status, FS_END);
        volume->driver->dir_close(dir);

        return entries;
    }
};

}  // namespace

TEST_P(CdRead, VolumeInformation)
{
    fs_volume_info info;

    ASSERT_EQ(volume->driver->info(volume, &info), FS_OK);
    EXPECT_STREQ(info.type, cdi() ? "CD-i" : "High Sierra");
    EXPECT_STREQ(info.label, "TESTDISC");
    EXPECT_EQ(info.cluster_size, 2048u);
    EXPECT_EQ(info.clusters * 2048, image.bytes.size());

    // The serial number sums every fourth byte of the volume descriptor, as ISO9660's does.
    uint8_t sum[4] = {};

    for(size_t i = 0; i < 2048; i++) sum[i % 4] += image.bytes[16 * 2048 + i];

    EXPECT_EQ(info.serial, (uint32_t)sum[0] << 24 | sum[1] << 16 | sum[2] << 8 | sum[3]);
}

TEST_P(CdRead, RootDirectory)
{
    auto entries = list("\\");

    EXPECT_FALSE(entries.count(".") || entries.count("..")) << "the root shows no \".\" and \"..\"";

    for(const char *name : {"README.TXT", "BIG.BIN", "SECRET.DAT", "SUBDIR"}) ASSERT_TRUE(entries.count(name)) << name;

    EXPECT_EQ(entries.size(), cdi() ? 6u : 4u);

    for(auto &[name, entry] : entries)
    {
        EXPECT_EQ(name.find(';'), std::string::npos) << name;
        EXPECT_TRUE(entry.attributes & FS_ATTR_READ_ONLY) << name;

        // Six-byte dates, without an offset from GMT, shown as recorded.
        EXPECT_EQ(entry.modified.year, 1988) << name;
        EXPECT_EQ(entry.modified.month, 5) << name;
        EXPECT_EQ(entry.modified.day, 17) << name;
        EXPECT_EQ(entry.modified.hour, 10) << name;
        EXPECT_EQ(entry.modified.minute, 20) << name;
        EXPECT_EQ(entry.modified.second, 30) << name;
    }

    EXPECT_TRUE(entries["SUBDIR"].attributes & FS_ATTR_DIRECTORY);
    EXPECT_FALSE(entries["README.TXT"].attributes & (FS_ATTR_DIRECTORY | FS_ATTR_HIDDEN));
    EXPECT_TRUE(entries["SECRET.DAT"].attributes & FS_ATTR_HIDDEN);
    EXPECT_EQ(entries["BIG.BIN"].size, 5000u);
    EXPECT_STREQ(entries["BIG.BIN"].short_name, "BIG.BIN");
}

TEST_P(CdRead, Subdirectories)
{
    auto sub = list("\\SUBDIR");

    EXPECT_TRUE(sub.count(".") && sub.count("..")) << "other directories show \".\" and \"..\"";
    EXPECT_TRUE(sub.count("NESTED.TXT"));
    ASSERT_TRUE(sub.count("DEEPER"));
    EXPECT_TRUE(sub["DEEPER"].attributes & FS_ATTR_DIRECTORY);

    auto deeper = list("\\subdir\\deeper");

    ASSERT_TRUE(deeper.count("EMPTY.TXT"));
    EXPECT_EQ(deeper["EMPTY.TXT"].size, 0u);
    EXPECT_EQ(read_file("\\SUBDIR\\DEEPER\\EMPTY.TXT"), "");
}

TEST_P(CdRead, Files)
{
    EXPECT_EQ(read_file("\\README.TXT"), "Hello from an old CD.\r\n");
    EXPECT_EQ(read_file("\\readme.txt"), "Hello from an old CD.\r\n");
    EXPECT_EQ(read_file("\\SUBDIR\\NESTED.TXT"), "nested");
    EXPECT_EQ(read_file("\\BIG.BIN"), pattern(5000, 3));

    // Across the block boundary, and past the end.
    EXPECT_EQ(read_file("\\BIG.BIN", 2040, 20), pattern(5000, 3).substr(2040, 20));
    EXPECT_EQ(read_file("\\BIG.BIN", 4990, 100), pattern(5000, 3).substr(4990));
}

TEST_P(CdRead, ReadOnly)
{
    EXPECT_EQ(volume->driver->create, nullptr);
    EXPECT_EQ(volume->driver->file_write, nullptr);
}

INSTANTIATE_TEST_SUITE_P(Formats, CdRead,
                         ::testing::Values(Param{CdImageWriter::HighSierra, 2048u},
                                           Param{CdImageWriter::HighSierra, 512u}, Param{CdImageWriter::Cdi, 2048u},
                                           Param{CdImageWriter::Cdi, 512u}),
                         [](const ::testing::TestParamInfo<Param> &info)
                         {
                             return std::string(info.param.format == CdImageWriter::Cdi ? "CDi" : "HighSierra") +
                                    std::to_string(info.param.sector_size);
                         });

namespace
{

fs_status mount(Image &image, fs_volume **volume)
{
    fs_device device = image.device(true);

    return fs_iso9660_driver.mount(&device, volume);
}

}  // namespace

TEST(CdiRead, NamesAreLatin1)
{
    CdImageWriter writer(CdImageWriter::Cdi);
    CdNode        tree = sample_tree(true);
    Image         image;
    fs_volume    *volume;
    fs_entry      entry;

    image.bytes       = writer.write(tree);
    image.sector_size = 2048;
    ASSERT_EQ(mount(image, &volume), FS_OK);

    ASSERT_EQ(fs_walk(volume, "\\caf\xC3\xA9.txt", &entry), FS_OK);
    EXPECT_STREQ(entry.name, "caf\xC3\xA9.txt");
    EXPECT_EQ(entry.size, 7u);

    ASSERT_EQ(fs_walk(volume, "\\Track01.cdda", &entry), FS_OK);
    EXPECT_STREQ(entry.name, "Track01.cdda");
    EXPECT_EQ(entry.size, 4096u);

    fs_unmount(volume);
}

TEST(CdiRead, AudioFilesAreNotData)
{
    CdImageWriter writer(CdImageWriter::Cdi);
    CdNode        tree = sample_tree(true);
    Image         image;
    fs_volume    *volume;
    fs_entry      entry;
    fs_file      *file;

    image.bytes       = writer.write(tree);
    image.sector_size = 2048;
    ASSERT_EQ(mount(image, &volume), FS_OK);
    ASSERT_EQ(fs_walk(volume, "\\TRACK01.CDDA", &entry), FS_OK);
    EXPECT_EQ(volume->driver->file_open(volume, &entry, &file), FS_UNSUPPORTED);
    fs_unmount(volume);
}

TEST(CdiRead, PathTableMustNameTheRoot)
{
    CdImageWriter writer(CdImageWriter::Cdi);
    CdNode        tree = sample_tree(true);
    Image         image;
    fs_volume    *volume = nullptr;

    image.bytes                = writer.write(tree);
    image.sector_size          = 2048;
    image.bytes[18 * 2048 + 6] = 0x12;  // The root's parent number.

    EXPECT_EQ(mount(image, &volume), FS_CORRUPT);
}

TEST(HighSierraRead, WrongRootRecordFallsBackToThePathTable)
{
    CdImageWriter writer(CdImageWriter::HighSierra);
    CdNode        tree = sample_tree(false);
    Image         image;
    fs_volume    *volume;
    fs_entry      entry;

    writer.break_root_record = true;
    image.bytes              = writer.write(tree);
    image.sector_size        = 2048;
    ASSERT_EQ(mount(image, &volume), FS_OK);
    EXPECT_EQ(fs_walk(volume, "\\SUBDIR\\NESTED.TXT", &entry), FS_OK);
    fs_unmount(volume);

    // With the path table wrong too, there is no root to read.
    image.bytes[18 * 2048 + 3] ^= 0xFF;
    EXPECT_EQ(mount(image, &volume), FS_CORRUPT);
}

TEST(HighSierraRead, WrongBlockSizeIsCorrupt)
{
    CdImageWriter writer(CdImageWriter::HighSierra);
    CdNode        tree = sample_tree(false);
    Image         image;
    fs_volume    *volume;

    image.bytes                  = writer.write(tree);
    image.sector_size            = 2048;
    image.bytes[16 * 2048 + 137] = 0x04;  // 1024 bytes.

    EXPECT_EQ(mount(image, &volume), FS_CORRUPT);
}

TEST(CdMount, OtherVolumesAreRefused)
{
    Image      image;
    fs_volume *volume;

    image.bytes.assign(40 * 2048, 0);
    image.sector_size = 2048;
    std::memcpy(&image.bytes[16 * 2048 + 9], "CDROX", 5);

    EXPECT_EQ(mount(image, &volume), FS_NOT_FS);
}