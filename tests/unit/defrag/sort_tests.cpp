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
 * @file sort_tests.cpp
 * @brief Unit tests for DEFRAG's directory sorting and clearing of unused space, on FAT12, FAT16, FAT32 and exFAT.
 */

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "fixture.h"
#include "sort.h"

namespace
{

struct Case
{
    const char *name;
    int         type;
    uint64_t    bytes;
    uint32_t    cluster_size;
    sort_key    key;
    bool        descending;
};

const Case cases[] = {
    {         "Fat12Name",           12,  4u << 20, 2048,      SORT_NAME, false},
    {     "Fat16NameDown",           16, 32u << 20, 2048,      SORT_NAME,  true},
    {    "Fat32Extension",           32, 64u << 20,  512, SORT_EXTENSION, false},
    {         "ExfatName", VOLUME_EXFAT, 32u << 20, 4096,      SORT_NAME, false},
    {     "ExfatSizeDown", VOLUME_EXFAT, 32u << 20, 4096,      SORT_SIZE,  true},
    {         "Fat16Size",           16, 32u << 20, 2048,      SORT_SIZE, false},
    {     "Fat32SizeDown",           32, 64u << 20,  512,      SORT_SIZE,  true},
    {         "Fat12Date",           12,  4u << 20, 2048,      SORT_DATE, false},
    {"ExfatExtensionDown", VOLUME_EXFAT, 32u << 20, 4096, SORT_EXTENSION,  true},
};

struct Listed
{
    std::string name;
    bool        directory;
    uint64_t    size;
};

std::string upper(std::string s)
{
    for(char &c : s) c = (char)toupper((unsigned char)c);

    return s;
}

std::string extension(const std::string &name)
{
    size_t dot = name.rfind('.');

    return dot == std::string::npos ? "" : upper(name.substr(dot + 1));
}

/** A directory's entries in the order lib/fs lists them, without "." and "..". */
std::vector<Listed> listing(const fs_device &device, bool exfat, const std::string &path)
{
    std::vector<Listed> out;
    fs_volume          *fs = nullptr;
    fs_entry            at, e;

    EXPECT_EQ((exfat ? fs_exfat_driver : fs_fat_driver).mount(&device, &fs), FS_OK);

    if(!fs) return out;

    fs->driver->root(fs, &at);

    // Down the path, a component at a time.
    for(size_t from = 1; from < path.size();)
    {
        size_t      next = path.find('\\', from);
        std::string part = path.substr(from, next == std::string::npos ? std::string::npos : next - from);
        fs_dir     *dir;
        bool        found = false;

        fs->driver->dir_open(fs, &at, &dir);

        while(!found && fs->driver->dir_read(dir, &e) == FS_OK)
            if(part == e.name)
            {
                at    = e;
                found = true;
            }

        fs->driver->dir_close(dir);
        EXPECT_TRUE(found) << part;
        from = next == std::string::npos ? path.size() : next + 1;
    }

    fs_dir *dir;

    fs->driver->dir_open(fs, &at, &dir);

    while(fs->driver->dir_read(dir, &e) == FS_OK)
        if(std::string(e.name) != "." && std::string(e.name) != "..")
            out.push_back({e.name, (e.attributes & FS_ATTR_DIRECTORY) != 0, e.size});

    fs->driver->dir_close(dir);
    fs_unmount(fs);
    return out;
}

/** The listing in the order the sort promises: directories first, then by the key, ties as they were. */
std::vector<Listed> sorted(std::vector<Listed> list, sort_key key, bool descending)
{
    std::stable_sort(list.begin(), list.end(),
                     [&](const Listed &a, const Listed &b)
                     {
                         if(a.directory != b.directory) return a.directory;

                         int r = 0;

                         if(key == SORT_EXTENSION) r = extension(a.name).compare(extension(b.name));

                         if(!r && (key == SORT_NAME || key == SORT_EXTENSION)) r = upper(a.name).compare(upper(b.name));

                         if(key == SORT_SIZE) r = a.size < b.size ? -1 : a.size > b.size;

                         return descending ? r > 0 : r < 0;
                     });

    return list;
}

std::string names(const std::vector<Listed> &list)
{
    std::string out;

    for(const auto &l : list) out += l.name + "|";

    return out;
}

/** Adds files of other extensions and sizes to the subdirectory and root, and a deleted file to each. */
void vary(Fragmented &f, bool exfat)
{
    fs_volume *fs = nullptr;
    fs_entry   root, sub, e;
    fs_dir    *dir;

    ASSERT_EQ((exfat ? fs_exfat_driver : fs_fat_driver).mount(&f.device, &fs), FS_OK);
    f.fs = fs;
    fs->driver->root(fs, &root);
    fs->driver->dir_open(fs, &root, &dir);

    while(fs->driver->dir_read(dir, &e) == FS_OK)
        if(std::string(e.name) == "Sub directory") sub = e;

    fs->driver->dir_close(dir);

    const char *extra[] = {"zeta.bin", "alpha.zip", "MIDDLE.TXT", "b", "gone soon.tmp"};
    int         size    = 7000;

    for(const char *name : extra)
        for(fs_entry *in : {&root, &sub})
        {
            ASSERT_EQ(fs->driver->create(fs, in, name, 0, &e), FS_OK) << name;
            f.write_file(e, pattern((size_t)(size -= 300), 5));
        }

    for(fs_entry *in : {&root, &sub})
    {
        fs->driver->dir_open(fs, in, &dir);

        while(fs->driver->dir_read(dir, &e) == FS_OK)
            if(std::string(e.name) == "gone soon.tmp") break;

        fs->driver->dir_close(dir);
        EXPECT_EQ(fs->driver->remove(fs, &e), FS_OK);
    }

    fs->driver->flush(fs);
    fs_unmount(fs);
    f.fs = nullptr;
}

class DefragSort : public ::testing::TestWithParam<Case>
{
};

TEST_P(DefragSort, SortsEveryDirectory)
{
    const Case &t     = GetParam();
    bool        exfat = t.type == VOLUME_EXFAT;
    Fragmented  f(t.bytes, t.type, t.cluster_size, true);

    vary(f, exfat);

    auto                                       before = snapshot(f.device, exfat);
    std::map<std::string, std::vector<Listed>> expected;

    for(const char *path : {"\\", "\\Sub directory", "\\Sub directory\\Deeper"})
        expected[path] = sorted(listing(f.device, exfat, path), t.key, t.descending);

    volume v;

    ASSERT_TRUE(volume_open(&f.device, &v));

    sort_options options{t.key, t.descending, true};
    unsigned     sorted_count = 0;

    for(uint32_t i = 0; i < v.object_count; i++)
    {
        if(v.objects[i].kind == OBJECT_FILE || v.objects[i].kind == OBJECT_SYSTEM) continue;

        move_status  error;
        sort_outcome outcome = sort_directory(&v, i, &options, &error);

        EXPECT_NE(outcome, SORT_FAILED) << v.objects[i].path << ": " << error;
        EXPECT_NE(outcome, SORT_SKIPPED) << v.objects[i].path;
        sorted_count += outcome == SORT_SORTED;
    }

    EXPECT_GE(sorted_count, 2u);
    expect_same_model(v, f.device);

    // The entries' new places are right: every object moves again without harm.
    for(uint32_t i = 0; i < v.object_count; i++)
    {
        if(!move_possible(&v, i)) continue;

        uint32_t count = v.objects[i].count, to = 0;

        for(uint32_t c = 2, run = 0; c < v.clusters + 2 && !to; c++)
            if((run = v.owner[c] == CLUSTER_FREE ? run + 1 : 0) == count) to = c - count + 1;

        ASSERT_NE(to, 0u);
        ASSERT_EQ(move_clusters(&v, i, 0, count, to, true), MOVE_OK) << v.objects[i].path;
    }

    expect_same_model(v, f.device);
    volume_close(&v);

    for(const auto &[path, list] : expected) EXPECT_EQ(names(listing(f.device, exfat, path)), names(list)) << path;

    EXPECT_TRUE(exfat ? fsck_exfat_clean(f.image) : fsck_fat_clean(f.image));

    auto after = snapshot(f.device, exfat);

    EXPECT_TRUE(after == before);

    // Sorted again, nothing changes.
    ASSERT_TRUE(volume_open(&f.device, &v));

    for(uint32_t i = 0; i < v.object_count; i++)
    {
        move_status error;

        if(v.objects[i].kind != OBJECT_FILE && v.objects[i].kind != OBJECT_SYSTEM)
            EXPECT_EQ(sort_directory(&v, i, &options, &error), SORT_UNCHANGED) << v.objects[i].path;
    }

    volume_close(&v);
}

INSTANTIATE_TEST_SUITE_P(Keys, DefragSort, ::testing::ValuesIn(cases),
                         [](const ::testing::TestParamInfo<Case> &info) { return std::string(info.param.name); });

/** Whether a deleted entry of the name's still in the directory's data, as UNDELETE would look for it. */
bool deleted_entry_kept(Image &image, const char *tail)
{
    std::string bytes(image.bytes.begin(), image.bytes.end());

    return bytes.find(tail) != std::string::npos;
}

TEST(DefragSort, KeepsDeletedEntries)
{
    Fragmented f(32u << 20, 16, 2048, true);

    vary(f, false);

    volume v;

    ASSERT_TRUE(volume_open(&f.device, &v));

    sort_options options{SORT_NAME, true, true};
    move_status  error;

    EXPECT_EQ(sort_directory(&v, index_of(v, "\\Sub directory"), &options, &error), SORT_SORTED);
    EXPECT_EQ(sort_directory(&v, 0, &options, &error), SORT_SORTED);
    volume_close(&v);

    // The short entry of "gone soon.tmp", its first letter deleted.
    EXPECT_TRUE(deleted_entry_kept(f.image, "\xE5ONESO~1TMP"));
    EXPECT_TRUE(fsck_fat_clean(f.image));
}

TEST(DefragSort, LeavesWhatItCannotReadAlone)
{
    Fragmented f(32u << 20, 16, 2048);
    volume     v;

    ASSERT_TRUE(volume_open(&f.device, &v));

    // A piece of a long name with no file after it, at the end of the root.
    uint8_t  orphan[32] = {0x41, 'x', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x0F, 0, 0x12};
    uint64_t at         = v.root_start * 512;

    while(f.image.bytes[at]) at += 32;

    memcpy(&f.image.bytes[at], orphan, 32);

    sort_options options{SORT_NAME, false, true};
    move_status  error;

    EXPECT_EQ(sort_directory(&v, 0, &options, &error), SORT_SKIPPED);
    volume_close(&v);
}

TEST(DefragWipe, ClearsEveryFreeCluster)
{
    for(int type : {16, VOLUME_EXFAT})
    {
        bool       exfat = type == VOLUME_EXFAT;
        Fragmented f(32u << 20, type, exfat ? 4096 : 2048, true);

        vary(f, exfat);

        auto   before = snapshot(f.device, exfat);
        volume v;

        ASSERT_TRUE(volume_open(&f.device, &v));

        // The deleted file's data is still there to be read.
        bool dirty = false;

        for(uint32_t c = 2; c < v.clusters + 2 && !dirty; c++)
            if(v.owner[c] == CLUSTER_FREE)
                for(uint32_t b = 0; b < v.cluster_bytes && !dirty; b++)
                    dirty = f.image.bytes[(v.data_start + (uint64_t)(c - 2) * v.cluster_sectors) * 512 + b] != 0;

        EXPECT_TRUE(dirty);

        uint64_t last = 0;

        ASSERT_TRUE(wipe_free(
            &v,
            [](void *context, uint64_t done, uint64_t)
            {
                *static_cast<uint64_t *>(context) = done;
                return true;
            },
            &last));

        uint32_t free = 0;

        for(uint32_t c = 2; c < v.clusters + 2; c++)
            if(v.owner[c] == CLUSTER_FREE)
            {
                free++;

                for(uint32_t b = 0; b < v.cluster_bytes; b++)
                    ASSERT_EQ(f.image.bytes[(v.data_start + (uint64_t)(c - 2) * v.cluster_sectors) * 512 + b], 0)
                        << "cluster " << c;
            }

        EXPECT_EQ(last, free);
        volume_close(&v);
        EXPECT_TRUE(exfat ? fsck_exfat_clean(f.image) : fsck_fat_clean(f.image));
        EXPECT_TRUE(snapshot(f.device, exfat) == before);
    }
}

}  // namespace