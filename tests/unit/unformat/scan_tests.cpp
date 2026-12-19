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
 * @file scan_tests.cpp
 * @brief Unit tests for UNFORMAT's directory scan: FAT and exFAT volumes filled, formatted again and rebuilt from their
 * data areas.
 */

#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <fs/format.h>

#include "image.h"
#include "scan.h"

namespace
{

/** A FAT or exFAT volume in memory, with helpers to fill it and read it back. */
struct Volume
{
    Image                   image;
    fs_volume              *volume = nullptr;
    fs_entry                root{};
    fs_fat_format_options   options{};
    fs_exfat_format_options exfat_options{};
    bool                    exfat = false;

    Volume(uint64_t bytes, fs_fat_format_options with = {})
    {
        options = with;
        image.bytes.assign(bytes, 0);
        format();
    }

    Volume(uint64_t bytes, fs_exfat_format_options with)
    {
        exfat         = true;
        exfat_options = with;
        image.bytes.assign(bytes, 0);
        format();
    }

    ~Volume() { unmount(); }

    void format()
    {
        unmount();
        fs_device device = image.device();
        ASSERT_EQ(exfat ? fs_exfat_format(&device, &exfat_options) : fs_fat_format(&device, &options), FS_OK);
        mount();
    }

    void mount()
    {
        unmount();
        fs_device device = image.device();
        ASSERT_EQ((exfat ? fs_exfat_driver : fs_fat_driver).mount(&device, &volume), FS_OK);
        ASSERT_EQ(volume->driver->root(volume, &root), FS_OK);
    }

    void unmount()
    {
        if(volume) fs_unmount(volume);

        volume = nullptr;
    }

    const fs_driver *d() { return volume->driver; }

    static std::string pattern(size_t size, int seed)
    {
        std::string data(size, '\0');

        for(size_t i = 0; i < size; i++) data[i] = (char)((i * 13 + seed) % 251);

        return data;
    }

    fs_entry directory(const fs_entry &in, const char *name)
    {
        fs_entry made{};

        EXPECT_EQ(d()->create(volume, &in, name, FS_ATTR_DIRECTORY, &made), FS_OK) << name;
        return made;
    }

    fs_entry create(const fs_entry &in, const char *name)
    {
        fs_entry made{};

        EXPECT_EQ(d()->create(volume, &in, name, 0, &made), FS_OK) << name;
        return made;
    }

    /** Writes @p data from @p offset in it, at that offset in the file. */
    void write(const fs_entry &entry, const std::string &data, size_t offset = 0)
    {
        fs_file *file;
        size_t   done;

        ASSERT_EQ(d()->file_open(volume, &entry, &file), FS_OK);
        ASSERT_EQ(d()->file_write(file, offset, data.data() + offset, data.size() - offset, &done), FS_OK);
        d()->file_close(file);
    }

    std::string read(const char *path)
    {
        fs_entry entry;
        fs_file *file;
        size_t   done;

        if(fs_walk(volume, path, &entry) != FS_OK) return "<not found>";

        std::string data(entry.size, '\0');

        if(d()->file_open(volume, &entry, &file) != FS_OK) return "<cannot open>";

        d()->file_read(file, 0, data.data(), data.size(), &done);
        d()->file_close(file);
        return data;
    }

    bool exists(const char *path)
    {
        fs_entry entry;

        return fs_walk(volume, path, &entry) == FS_OK;
    }

    scan_status rebuild(bool write, scan_result *result, std::map<std::string, uint64_t> *found = nullptr)
    {
        unmount();

        fs_device   device = image.device();
        scan_status status = (exfat ? scan_exfat : scan_fat)(
            &device, write,
            [](void *context, const char *path, bool dir, uint64_t size, bool)
            {
                if(context) (*static_cast<std::map<std::string, uint64_t> *>(context))[path] = dir ? UINT64_MAX : size;
            },
            found, result);

        mount();
        return status;
    }
};

/**
 * Fills a volume: a root file first, whose clusters what the new root gets later takes, then two top directories, one
 * with a subdirectory and a directory of many entries.
 */
void fill(Volume &v)
{
    v.write(v.create(v.root, "ROOT.TXT"), Volume::pattern(16384, 4));

    fs_entry docs = v.directory(v.root, "DOCS");
    fs_entry deep = v.directory(docs, "DEEP");
    fs_entry many = v.directory(v.root, "MANY");

    // MANY's entries before any data, so that the directory's clusters follow each other.
    std::vector<fs_entry> files;

    for(int i = 0; i < 40; i++) files.push_back(v.create(many, ("F" + std::to_string(i) + ".DAT").c_str()));

    v.write(v.create(docs, "ONE.TXT"), Volume::pattern(3000, 1));
    v.write(v.create(docs, "TWO.TXT"), Volume::pattern(700, 2));
    v.write(v.create(deep, "THREE.BIN"), Volume::pattern(20000, 3));

    for(int i = 0; i < 40; i++) v.write(files[i], Volume::pattern(600 + i * 10, 10 + i));
}

void check(Volume &v)
{
    EXPECT_TRUE(v.read("\\SUBDIR.1\\ONE.TXT") == Volume::pattern(3000, 1)) << "\\SUBDIR.1\\ONE.TXT";
    EXPECT_TRUE(v.read("\\SUBDIR.1\\TWO.TXT") == Volume::pattern(700, 2)) << "\\SUBDIR.1\\TWO.TXT";
    EXPECT_TRUE(v.read("\\SUBDIR.1\\DEEP\\THREE.BIN") == Volume::pattern(20000, 3)) << "\\SUBDIR.1\\DEEP\\THREE.BIN";
    EXPECT_TRUE(v.read("\\SUBDIR.2\\F0.DAT") == Volume::pattern(600, 10)) << "\\SUBDIR.2\\F0.DAT";
    EXPECT_TRUE(v.read("\\SUBDIR.2\\F39.DAT") == Volume::pattern(990, 49)) << "\\SUBDIR.2\\F39.DAT";
    EXPECT_FALSE(v.exists("\\ROOT.TXT")) << "the root's files went with it";
    EXPECT_TRUE(v.exfat ? fsck_exfat_clean(v.image) : fsck_fat_clean(v.image));
}

}  // namespace

TEST(UnformatScan, Floppy)
{
    Volume v(1474560);

    fill(v);
    v.format();
    EXPECT_FALSE(v.exists("\\DOCS"));

    scan_result                     result;
    std::map<std::string, uint64_t> found;

    ASSERT_EQ(v.rebuild(true, &result, &found), SCAN_OK);
    EXPECT_EQ(result.directories, 3u);
    EXPECT_EQ(result.files, 43u);
    EXPECT_EQ(result.truncated, 0u);
    EXPECT_EQ(found["\\SUBDIR.1\\DEEP"], UINT64_MAX);
    EXPECT_EQ(found["\\SUBDIR.1\\DEEP\\THREE.BIN"], 20000u);
    check(v);
}

TEST(UnformatScan, Fat32)
{
    fs_fat_format_options options{};

    options.type         = 32;
    options.cluster_size = 512;

    Volume v(40u << 20, options);

    fill(v);
    v.format();

    scan_result result;

    ASSERT_EQ(v.rebuild(true, &result), SCAN_OK);
    EXPECT_EQ(result.files, 43u);
    check(v);
}

TEST(UnformatScan, TestingWritesNothing)
{
    Volume v(1474560);

    fill(v);
    v.format();

    std::vector<uint8_t> formatted = v.image.bytes;
    scan_result          result;

    v.unmount();
    ASSERT_EQ(v.rebuild(false, &result), SCAN_OK);
    EXPECT_EQ(result.directories, 3u);
    EXPECT_EQ(v.image.bytes, formatted);
}

TEST(UnformatScan, NothingToFind)
{
    Volume      v(1474560);
    scan_result result;

    EXPECT_EQ(v.rebuild(true, &result), SCAN_NONE);
}

TEST(UnformatScan, CutsFilesThatRunIntoOthers)
{
    Volume   v(1474560);
    fs_entry dir = v.directory(v.root, "D");
    fs_entry a   = v.create(dir, "A.TXT");

    // A's second half, added after B was written, comes after B's clusters: taken as following each other, A runs
    // into B, which loses them.
    v.write(a, Volume::pattern(1500, 1));
    v.write(v.create(dir, "B.TXT"), Volume::pattern(1500, 2));
    ASSERT_EQ(fs_walk(v.volume, "\\D\\A.TXT", &a), FS_OK);
    v.write(a, Volume::pattern(3000, 1), 1500);
    v.format();

    scan_result result;

    ASSERT_EQ(v.rebuild(true, &result), SCAN_OK);
    EXPECT_EQ(result.truncated, 1u);
    EXPECT_TRUE(v.read("\\SUBDIR.1\\A.TXT").substr(0, 1500) == Volume::pattern(1500, 1)) << "\\SUBDIR.1\\A.TXT";
    EXPECT_EQ(v.read("\\SUBDIR.1\\B.TXT").size(), 0u);
    EXPECT_TRUE(fsck_fat_clean(v.image));
}

TEST(UnformatScan, Exfat)
{
    // Clusters of 4 KiB hold MANY's entries in one; smaller ones put DOS64's short names file between its clusters, and
    // a directory in pieces comes back as several.
    fs_exfat_format_options options{};

    options.cluster_size = 4096;

    Volume v(16u << 20, options);

    fill(v);
    v.format();
    EXPECT_FALSE(v.exists("\\DOCS"));

    // A file the new root holds, as FORMAT's MIRORSAV.FIL, keeps its clusters.
    v.write(v.create(v.root, "KEEP.TXT"), Volume::pattern(4000, 7));

    scan_result                     result;
    std::map<std::string, uint64_t> found;

    ASSERT_EQ(v.rebuild(true, &result, &found), SCAN_OK);
    EXPECT_EQ(result.directories, 3u);
    EXPECT_EQ(result.files, 46u) << "with each directory's short names file, which DOS64 keeps on exFAT";
    EXPECT_EQ(result.truncated, 0u);
    EXPECT_EQ(found["\\SUBDIR.1\\DEEP\\THREE.BIN"], 20000u);
    EXPECT_TRUE(v.read("\\KEEP.TXT") == Volume::pattern(4000, 7));
    check(v);
}

TEST(UnformatScan, ExfatTestingWritesNothing)
{
    Volume v(16u << 20, fs_exfat_format_options{});

    fill(v);
    v.format();

    std::vector<uint8_t> formatted = v.image.bytes;
    scan_result          result;

    v.unmount();
    ASSERT_EQ(v.rebuild(false, &result), SCAN_OK);
    EXPECT_EQ(result.directories, 3u);
    EXPECT_EQ(v.image.bytes, formatted);
}