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
 * @file btrfsfs_tests.cpp
 * @brief Unit tests for btrfs as one of lib/fs's file systems (drivers/fs/btrfs/btrfsfs.c), BTRFS.IFS's part that
 * gives DOS its names, aliases, attributes and times, on the images make-images.sh builds.
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "btrfsfs.h"

namespace
{
long blocks;  // Blocks the volumes' device gave that it has not taken back.

void *count_allocate(size_t size)
{
    void *block = std::malloc(size ? size : 1);
    if(block) blocks++;
    return block;
}

void count_free(void *pointer)
{
    if(pointer) blocks--;
    std::free(pointer);
}

/** An image file as an fs_device, in 512-byte sectors. */
struct Image
{
    FILE    *file   = nullptr;
    uint64_t size   = 0;
    bool     broken = false;  // Every read fails, as a device not there yet.

    ~Image()
    {
        if(file) std::fclose(file);
    }

    bool open(const std::string &name)
    {
        file = std::fopen((std::string(DOS64_BTRFS_IMAGES) + "/" + name).c_str(), "rb");
        if(!file) return false;
        std::fseek(file, 0, SEEK_END);
        size = (uint64_t)std::ftell(file);
        return size > 0;
    }

    static bool read(void *context, uint64_t sector, uint32_t count, void *buffer)
    {
        auto *self = static_cast<Image *>(context);
        if(self->broken) return false;
        if(std::fseek(self->file, (long)(sector * 512), SEEK_SET) != 0) return false;
        return std::fread(buffer, 512, count, self->file) == count;
    }

    static int read_other(void *context, uint64_t sector, uint32_t count, void *buffer)
    { return read(context, sector, count, buffer) ? 0 : 1; }

    fs_device device()
    {
        fs_device d{};
        d.sector_size = 512;
        d.sectors     = size / 512;
        d.read_only   = true;
        d.read        = &Image::read;
        d.context     = this;
        d.allocate    = count_allocate;
        d.free        = count_free;
        d.codepage    = nls_codepage_find(437);
        return d;
    }
};

/** A volume mounted from images, unmounted at the end of the test. */
struct Mounted
{
    Image                     image;
    std::vector<Image>        others;
    fs_volume                *volume = nullptr;
    fs_status                 status = FS_NOT_FS;
    std::vector<btrfs_device> other_devices;

    explicit Mounted(size_t other_count = 0) : others(other_count) {}

    ~Mounted()
    {
        if(volume) fs_unmount(volume);
    }

    bool open(const std::string &name) { return image.open(name); }

    fs_status mount(btrfsfs_options options = {})
    {
        fs_device device = image.device();

        for(auto &other : others) other_devices.push_back({&Image::read_other, &other, other.size / 512, 512});

        options.others      = other_devices.data();
        options.other_count = (unsigned)other_devices.size();
        status              = btrfsfs_mount(&device, &options, &volume);
        return status;
    }
};

#define OPEN_OR_SKIP(mounted, name) \
    if(!(mounted).open(name)) GTEST_SKIP() << "test images were not built"

std::vector<fs_entry> list(fs_volume *volume, const char *path)
{
    std::vector<fs_entry> entries;
    fs_entry              directory, entry;
    fs_dir               *dir;

    EXPECT_EQ(fs_walk(volume, path, &directory), FS_OK) << path;
    if(volume->driver->dir_open(volume, &directory, &dir) != FS_OK) return entries;
    while(volume->driver->dir_read(dir, &entry) == FS_OK) entries.push_back(entry);
    volume->driver->dir_close(dir);
    return entries;
}

std::string read_all(fs_volume *volume, const char *path)
{
    fs_entry entry;
    fs_file *file;
    EXPECT_EQ(fs_walk(volume, path, &entry), FS_OK) << path;
    if(volume->driver->file_open(volume, &entry, &file) != FS_OK) return "<not opened>";

    std::string data(entry.size, '\0');
    size_t      done = 0;
    EXPECT_EQ(volume->driver->file_read(file, 0, data.data(), data.size(), &done), FS_OK);
    EXPECT_EQ(done, data.size());
    volume->driver->file_close(file);
    return data;
}

const fs_entry *named(const std::vector<fs_entry> &entries, const std::string &name)
{
    for(const auto &e : entries)
        if(name == e.name) return &e;
    return nullptr;
}
}  // namespace

TEST(BtrfsFs, TellsTheVolume)
{
    Mounted m;
    OPEN_OR_SKIP(m, "plain.img");
    ASSERT_EQ(m.mount(), FS_OK);

    fs_volume_info info;
    ASSERT_EQ(m.volume->driver->info(m.volume, &info), FS_OK);
    EXPECT_STREQ(info.type, "btrfs");
    EXPECT_STREQ(info.label, "DOS64BTRFS");
    EXPECT_NE(info.serial, 0u);
    EXPECT_EQ(info.cluster_size, 4096u);
    EXPECT_EQ(info.clusters, 256u * 1024 * 1024 / 4096);
    EXPECT_LT(info.free_clusters, info.clusters);
}

TEST(BtrfsFs, RefusesWhatIsNotBtrfs)
{
    Mounted m;
    OPEN_OR_SKIP(m, "raid0-1.img");
    m.image.size = 64 * 1024;  // Too short to hold the superblock.
    EXPECT_EQ(m.mount(), FS_NOT_FS);
}

TEST(BtrfsFs, FindsNamesWithoutRegardToCase)
{
    Mounted m;
    OPEN_OR_SKIP(m, "zstd.img");
    ASSERT_EQ(m.mount(), FS_OK);

    EXPECT_EQ(read_all(m.volume, "\\HELLO.TXT"), "Hello from btrfs!\n");
    EXPECT_EQ(read_all(m.volume, "\\Deep\\A\\b\\C\\d\\E\\DEEP.txt"), "Deep inside.\n");
    EXPECT_EQ(read_all(m.volume, "\\TEXT\\lorem.TXT").size(), 10000u * 58);

    fs_entry entry;
    EXPECT_EQ(fs_walk(m.volume, "\\nothing.txt", &entry), FS_NOT_FOUND);
}

TEST(BtrfsFs, GivesEveryLongNameAnAlias)
{
    Mounted m;
    OPEN_OR_SKIP(m, "plain.img");
    ASSERT_EQ(m.mount(), FS_OK);

    auto                  root = list(m.volume, "\\");
    std::set<std::string> aliases;

    for(const auto &e : root)
    {
        EXPECT_NE(e.short_name[0], '\0') << e.name;
        EXPECT_TRUE(aliases.insert(e.short_name).second) << e.short_name;

        // The alias finds the same entry as the long name.
        fs_entry by_alias, by_name;
        ASSERT_EQ(fs_walk(m.volume, (std::string("\\") + e.short_name).c_str(), &by_alias), FS_OK) << e.short_name;
        ASSERT_EQ(fs_walk(m.volume, (std::string("\\") + e.name).c_str(), &by_name), FS_OK) << e.name;
        EXPECT_EQ(by_alias.id, by_name.id);
        EXPECT_EQ(by_alias.position, by_name.position);
    }

    ASSERT_NE(named(root, "hello.txt"), nullptr);
    EXPECT_STREQ(named(root, "hello.txt")->short_name, "HELLO.TXT");
    ASSERT_NE(named(root, "Ñandú café.txt"), nullptr);
    // Code page 437 has no capital Ú: the letter stays as it is.
    EXPECT_STREQ(named(root, "Ñandú café.txt")->short_name, "ÑANDúC~1.TXT");

    std::string long_name = std::string("Long name Long name Long name Long name Long name Long name Long name "
                                        "Long name Long name Long name Long name Long name Long name Long name "
                                        "Long name Long name Long name Long name Long name Long name Long name "
                                        "Long name Long name Long name Long name Long name ")
                                .substr(0, 251) +
                            ".txt";
    ASSERT_NE(named(root, long_name), nullptr);
    EXPECT_STREQ(named(root, long_name)->short_name, "LONGNA~1.TXT");
    EXPECT_EQ(read_all(m.volume, "\\LONGNA~1.TXT"), "Long name.\n");
}

TEST(BtrfsFs, ShowsAttributesAndTimes)
{
    Mounted m;
    OPEN_OR_SKIP(m, "lzo.img");
    ASSERT_EQ(m.mount(), FS_OK);

    auto root = list(m.volume, "\\");

    const fs_entry *hello = named(root, "hello.txt");
    ASSERT_NE(hello, nullptr);
    EXPECT_EQ(hello->attributes, 0);
    EXPECT_EQ(hello->size, 18u);
    EXPECT_EQ(hello->modified.year, 2001);
    EXPECT_EQ(hello->modified.month, 2);
    EXPECT_EQ(hello->modified.day, 3);
    EXPECT_EQ(hello->modified.hour, 4);
    EXPECT_EQ(hello->modified.minute, 5);
    EXPECT_EQ(hello->modified.second, 6);
    EXPECT_NE(hello->created.year, 0);

    EXPECT_EQ(named(root, "readonly.txt")->attributes, FS_ATTR_READ_ONLY);
    EXPECT_EQ(named(root, ".hidden")->attributes, FS_ATTR_HIDDEN);
    EXPECT_EQ(named(root, "text")->attributes, FS_ATTR_DIRECTORY);
    EXPECT_EQ(named(root, "text")->size, 0u);
}

TEST(BtrfsFs, ShowsTimesInLocalTime)
{
    Mounted m;
    OPEN_OR_SKIP(m, "plain.img");

    btrfsfs_options options{};
    options.local_time = [](int64_t utc) { return utc + 2 * 3600 + 30 * 60; };
    ASSERT_EQ(m.mount(options), FS_OK);

    const fs_entry *hello = named(list(m.volume, "\\"), "hello.txt");
    ASSERT_NE(hello, nullptr);
    EXPECT_EQ(hello->modified.day, 3);
    EXPECT_EQ(hello->modified.hour, 6);
    EXPECT_EQ(hello->modified.minute, 35);
}

TEST(BtrfsFs, ShowsSymbolicLinksAsWhatTheyName)
{
    Mounted m;
    OPEN_OR_SKIP(m, "zlib.img");
    ASSERT_EQ(m.mount(), FS_OK);

    auto root = list(m.volume, "\\");
    ASSERT_NE(named(root, "link"), nullptr);
    EXPECT_EQ(named(root, "link")->attributes, 0);
    EXPECT_EQ(named(root, "link")->size, 10000u * 58);
    EXPECT_EQ(named(root, "abslink")->size, 18u);
    EXPECT_EQ(named(root, "dirlink")->attributes, FS_ATTR_DIRECTORY);

    EXPECT_EQ(read_all(m.volume, "\\abslink"), "Hello from btrfs!\n");
    EXPECT_EQ(read_all(m.volume, "\\DIRLINK\\B\\C\\D\\E\\DEEP.TXT"), "Deep inside.\n");
    EXPECT_EQ(list(m.volume, "\\dirlink").size(), 1u);
}

TEST(BtrfsFs, ListsAndFindsManyFiles)
{
    Mounted m;
    OPEN_OR_SKIP(m, "plain.img");
    ASSERT_EQ(m.mount(), FS_OK);

    auto many = list(m.volume, "\\many");
    ASSERT_EQ(many.size(), 1000u);

    // Each file is found by its name, in a directory read once and kept, and read.
    for(int i = 0; i < 1000; i += 37)
    {
        char name[32], text[32];
        std::snprintf(name, sizeof(name), "\\MANY\\F%04d.TXT", i);
        std::snprintf(text, sizeof(text), "File %04d.\n", i);
        EXPECT_EQ(read_all(m.volume, name), text);
    }

    // Two listings at once, and lookups in other directories meanwhile.
    fs_entry directory, entry;
    fs_dir  *first, *second;
    ASSERT_EQ(fs_walk(m.volume, "\\many", &directory), FS_OK);
    ASSERT_EQ(m.volume->driver->dir_open(m.volume, &directory, &first), FS_OK);
    ASSERT_EQ(m.volume->driver->dir_open(m.volume, &directory, &second), FS_OK);
    ASSERT_EQ(m.volume->driver->dir_read(first, &entry), FS_OK);
    EXPECT_STREQ(entry.name, many[0].name);

    for(const char *path : {"\\deep", "\\deep\\a", "\\deep\\a\\b", "\\deep\\a\\b\\c", "\\deep\\a\\b\\c\\d", "\\text",
                            "\\deep\\a\\b\\c\\d\\e", "\\dirlink", "\\dirlink\\b", "\\"})
        list(m.volume, path);

    ASSERT_EQ(m.volume->driver->dir_read(first, &entry), FS_OK);
    EXPECT_STREQ(entry.name, many[1].name);
    ASSERT_EQ(m.volume->driver->dir_read(second, &entry), FS_OK);
    EXPECT_STREQ(entry.name, many[0].name);
    m.volume->driver->dir_close(first);
    m.volume->driver->dir_close(second);
}

TEST(BtrfsFs, ChoosesTheSubvolume)
{
    {
        Mounted m;
        OPEN_OR_SKIP(m, "subvol.img");
        ASSERT_EQ(m.mount(), FS_OK);
        EXPECT_EQ(read_all(m.volume, "\\INSIDE.TXT"), "Inside.\n");
        EXPECT_EQ(read_all(m.volume, "\\nested\\n.txt"), "Nested.\n");
    }

    {
        Mounted         m;
        btrfsfs_options options{};
        options.subvolume = 5;
        ASSERT_TRUE(m.open("subvol.img"));
        ASSERT_EQ(m.mount(options), FS_OK);
        EXPECT_EQ(read_all(m.volume, "\\top.txt"), "Top.\n");
        EXPECT_EQ(read_all(m.volume, "\\@home\\home.txt"), "Home.\n");
    }

    for(const char *path : {"@home", "@HOME", "/@home/", "\\@Home"})
    {
        Mounted         m;
        btrfsfs_options options{};
        options.subvolume_path = path;
        ASSERT_TRUE(m.open("subvol.img"));
        ASSERT_EQ(m.mount(options), FS_OK) << path;
        EXPECT_EQ(read_all(m.volume, "\\home.txt"), "Home.\n");

        btrfs_info info;
        btrfsfs_info(m.volume, &info);
        EXPECT_GT(info.subvolume, 255u);
        EXPECT_NE(info.subvolume, info.default_subvolume);
    }

    {
        Mounted         m;
        btrfsfs_options options{};
        options.subvolume_path = "@/nested";
        ASSERT_TRUE(m.open("subvol.img"));
        ASSERT_EQ(m.mount(options), FS_OK);
        EXPECT_EQ(read_all(m.volume, "\\n.txt"), "Nested.\n");
    }

    // What is not a subvolume, or not there, is refused.
    for(const char *path : {"plain", "top.txt", "@away"})
    {
        Mounted         m;
        btrfsfs_options options{};
        options.subvolume_path = path;
        ASSERT_TRUE(m.open("subvol.img"));
        EXPECT_EQ(m.mount(options), FS_NOT_FOUND) << path;
        EXPECT_EQ(m.volume, nullptr);
    }

    Mounted         m;
    btrfsfs_options options{};
    options.subvolume = 9999;
    ASSERT_TRUE(m.open("subvol.img"));
    EXPECT_EQ(m.mount(options), FS_NOT_FOUND);
}

TEST(BtrfsFs, ReadsAVolumeOverSeveralDevices)
{
    Mounted m(1);
    OPEN_OR_SKIP(m, "raid0-2.img");
    ASSERT_TRUE(m.others[0].open("raid0-1.img"));
    ASSERT_EQ(m.mount(), FS_OK);
    EXPECT_EQ(read_all(m.volume, "\\HELLO.TXT"), "Hello from btrfs RAID!\n");
    EXPECT_EQ(read_all(m.volume, "\\stripes.bin").substr(512 * 2047, 8), "S0007ff\n");
}

TEST(BtrfsFs, PutsOffTheMountOfAVolumeNotWhole)
{
    // RAID 0's second device is not there yet: the mount fails, unless it is put off.
    {
        Mounted m(1);
        OPEN_OR_SKIP(m, "raid0-1.img");
        ASSERT_TRUE(m.others[0].open("raid0-2.img"));
        m.others[0].broken = true;
        EXPECT_NE(m.mount(), FS_OK);
    }

    Mounted m(1);
    ASSERT_TRUE(m.open("raid0-1.img"));
    ASSERT_TRUE(m.others[0].open("raid0-2.img"));
    m.others[0].broken = true;

    btrfsfs_options options{};
    options.put_off = true;
    ASSERT_EQ(m.mount(options), FS_OK);
    EXPECT_FALSE(btrfsfs_is_mounted(m.volume));

    fs_volume_info info;
    ASSERT_EQ(m.volume->driver->info(m.volume, &info), FS_OK);
    EXPECT_STREQ(info.label, "raid0");
    EXPECT_NE(info.serial, 0u);

    fs_entry entry;
    EXPECT_EQ(fs_walk(m.volume, "\\hello.txt", &entry), FS_IO_ERROR);

    // The device comes: the volume is mounted at its next use, its serial number the same.
    m.others[0].broken = false;
    EXPECT_EQ(read_all(m.volume, "\\HELLO.TXT"), "Hello from btrfs RAID!\n");
    EXPECT_TRUE(btrfsfs_is_mounted(m.volume));

    fs_volume_info now;
    ASSERT_EQ(m.volume->driver->info(m.volume, &now), FS_OK);
    EXPECT_EQ(now.serial, info.serial);
    EXPECT_GT(now.clusters, 0u);
}

TEST(BtrfsFs, GivesBackAllItsMemory)
{
    long before = blocks;

    {
        Mounted m;
        OPEN_OR_SKIP(m, "plain.img");
        ASSERT_EQ(m.mount(), FS_OK);
        list(m.volume, "\\many");
        read_all(m.volume, "\\deep\\a\\b\\c\\d\\e\\deep.txt");
        read_all(m.volume, "\\dirlink\\b\\c\\d\\e\\deep.txt");
    }

    {
        Mounted         m;
        btrfsfs_options options{};
        options.subvolume_path = "plain";
        ASSERT_TRUE(m.open("subvol.img"));
        EXPECT_EQ(m.mount(options), FS_NOT_FOUND);
    }

    EXPECT_EQ(blocks, before);
}