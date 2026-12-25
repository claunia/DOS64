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
 * @file fat_write_tests.cpp
 * @brief Unit tests for writing FAT volumes; the results are checked by remounting and by fsck.fat.
 */

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "image.h"

namespace
{

class FatWrite : public ::testing::TestWithParam<const char *>
{
protected:
    Image      image;
    fs_volume *volume = nullptr;
    fs_entry   root{};

    void SetUp() override
    {
        std::string path = image_path(GetParam());

        if(path.empty()) GTEST_SKIP() << "test images were not built";

        ASSERT_TRUE(image.load(path));
        mount();
    }

    void TearDown() override
    {
        if(volume) fs_unmount(volume);
    }

    void mount()
    {
        if(volume) fs_unmount(volume);

        fs_device device = image.device();

        ASSERT_EQ(fs_fat_driver.mount(&device, &volume), FS_OK);
        ASSERT_EQ(volume->driver->root(volume, &root), FS_OK);
    }

    const fs_driver *d() { return volume->driver; }

    std::string pattern(size_t size, int seed)
    {
        std::string data(size, '\0');

        for(size_t i = 0; i < size; i++) data[i] = (char)((i * 13 + seed) % 251);

        return data;
    }

    void write_file(const fs_entry &directory, const char *name, const std::string &data)
    {
        fs_entry entry;
        fs_file *file;
        size_t   done;

        ASSERT_EQ(d()->create(volume, &directory, name, 0, &entry), FS_OK) << name;
        ASSERT_EQ(d()->file_open(volume, &entry, &file), FS_OK);
        ASSERT_EQ(d()->file_write(file, 0, data.data(), data.size(), &done), FS_OK);
        ASSERT_EQ(done, data.size());
        d()->file_close(file);
    }

    std::string read_file(const char *path)
    {
        fs_entry entry;
        fs_file *file;
        size_t   done;

        if(fs_walk(volume, path, &entry) != FS_OK) return "<not found>";

        std::string data(entry.size, '\0');

        EXPECT_EQ(d()->file_open(volume, &entry, &file), FS_OK);
        EXPECT_EQ(d()->file_read(file, 0, data.data(), data.size(), &done), FS_OK);
        d()->file_close(file);

        return data;
    }

    bool fsck_clean() { return fsck_fat_clean(image); }
};

}  // namespace

TEST_P(FatWrite, CreateWriteAndReadBack)
{
    std::string big = pattern(150000, 1), small = "Written by DOS64\r\n";

    write_file(root, "Created by DOS64.txt", small);
    write_file(root, "BIG2.BIN", big);

    mount();

    EXPECT_EQ(read_file("\\Created by DOS64.txt"), small);
    EXPECT_EQ(read_file("\\CREATE~1.TXT"), small);
    EXPECT_EQ(read_file("\\big2.bin"), big);
    EXPECT_EQ(read_file("\\README.TXT"), "Hello from DOS64\r\n") << "the existing files are untouched";
    EXPECT_TRUE(fsck_clean());
}

TEST_P(FatWrite, DirectoriesAndManyEntries)
{
    fs_entry folder, many;

    ASSERT_EQ(d()->create(volume, &root, "New Folder", FS_ATTR_DIRECTORY, &folder), FS_OK);

    for(int i = 0; i < 60; i++)
    {
        std::string name = "a rather long file name number " + std::to_string(i) + ".txt";

        write_file(folder, name.c_str(), std::to_string(i));
    }

    ASSERT_EQ(fs_walk(volume, "\\many", &many), FS_OK);
    write_file(many, "one more.txt", "more");

    mount();

    EXPECT_EQ(read_file("\\New Folder\\a rather long file name number 42.txt"), "42");
    EXPECT_EQ(read_file("\\NEWFOL~1\\a rather long file name number 59.txt"), "59");
    EXPECT_EQ(read_file("\\many\\one more.txt"), "more");
    EXPECT_EQ(read_file("\\many\\file number 100.txt"), "100");
    EXPECT_TRUE(fsck_clean());
}

TEST_P(FatWrite, ShortNamesKeepTheCase)
{
    fs_entry made;

    // Each part in one case: the 8.3 entry alone, with the NT flags for lower case.
    ASSERT_EQ(d()->create(volume, &root, "lower.txt", 0, &made), FS_OK);
    EXPECT_STREQ(made.short_name, "LOWER.TXT");
    ASSERT_EQ(d()->create(volume, &root, "base.TXT", 0, &made), FS_OK);
    ASSERT_EQ(d()->create(volume, &root, "UPPER.TXT", 0, &made), FS_OK);

    // Both cases in a part: a long name, and the short name without a numeric tail.
    ASSERT_EQ(d()->create(volume, &root, "Mixed.Txt", 0, &made), FS_OK);
    EXPECT_STREQ(made.short_name, "MIXED.TXT");

    mount();

    fs_entry entry;

    for(const char *name : {"lower.txt", "base.TXT", "UPPER.TXT", "Mixed.Txt"})
    {
        ASSERT_EQ(fs_walk(volume, (std::string("\\") + name).c_str(), &entry), FS_OK) << name;
        EXPECT_STREQ(entry.name, name);
    }

    ASSERT_EQ(fs_walk(volume, "\\LOWER.TXT", &entry), FS_OK);
    EXPECT_STREQ(entry.name, "lower.txt");
    EXPECT_STREQ(entry.short_name, "LOWER.TXT") << "short names are upper case; the flags shape the name shown";
    ASSERT_EQ(fs_walk(volume, "\\MIXED.TXT", &entry), FS_OK);
    EXPECT_STREQ(entry.name, "Mixed.Txt");
    EXPECT_TRUE(fsck_clean());
}

TEST_P(FatWrite, ExistingNamesAreRefused)
{
    fs_entry entry;

    EXPECT_EQ(d()->create(volume, &root, "readme.txt", 0, &entry), FS_EXISTS);
    EXPECT_EQ(d()->create(volume, &root, "longfi~1.txt", 0, &entry), FS_EXISTS) << "aliases count too";
    EXPECT_EQ(d()->create(volume, &root, "bad|name", 0, &entry), FS_NAME_INVALID);
    EXPECT_EQ(d()->create(volume, &root, "..", 0, &entry), FS_NAME_INVALID);
}

TEST_P(FatWrite, RunsOfClustersMoveInOneTransfer)
{
    // A file written at once into free space is in a row on the disk: reading it takes a few transfers, not one for
    // each cluster.
    std::string big     = pattern(150000, 3);
    int         written = image.writes;

    write_file(root, "RUN.BIN", big);
    EXPECT_LE(image.writes - written, 48) << "the FAT's sectors once each for its copies, not for every cluster";
    mount();

    int before = image.reads;

    EXPECT_EQ(read_file("\\RUN.BIN"), big);
    EXPECT_LE(image.reads - before, 16) << "one transfer for each run, and the directory's and the FAT's sectors";

    // A file in pieces, another file's clusters between them, reads and writes back right through the runs' ends.
    std::string first = pattern(5000, 4), second = pattern(90001, 5), other = pattern(7000, 6);
    fs_entry    entry;
    fs_file    *file;
    size_t      done;

    write_file(root, "PIECES.BIN", first);
    write_file(root, "BETWEEN.BIN", other);
    ASSERT_EQ(fs_walk(volume, "\\PIECES.BIN", &entry), FS_OK);
    ASSERT_EQ(d()->file_open(volume, &entry, &file), FS_OK);
    ASSERT_EQ(d()->file_write(file, first.size(), second.data(), second.size(), &done), FS_OK);
    ASSERT_EQ(done, second.size());
    d()->file_close(file);
    mount();

    EXPECT_EQ(read_file("\\PIECES.BIN"), first + second);
    EXPECT_EQ(read_file("\\BETWEEN.BIN"), other);

    // Read again in pieces that start and end inside sectors and clusters.
    std::string whole = first + second, pieces(whole.size(), '\0');

    ASSERT_EQ(fs_walk(volume, "\\PIECES.BIN", &entry), FS_OK);
    ASSERT_EQ(d()->file_open(volume, &entry, &file), FS_OK);

    for(size_t at = 0; at < whole.size(); at += done)
    {
        ASSERT_EQ(d()->file_read(file, at, &pieces[at], 33333, &done), FS_OK);
        ASSERT_GT(done, 0u);
    }

    d()->file_close(file);
    EXPECT_EQ(pieces, whole);
    EXPECT_TRUE(fsck_clean());
}

TEST_P(FatWrite, OverwriteExtendAndTruncate)
{
    fs_entry entry;
    fs_file *file;
    size_t   done;

    write_file(root, "grow.bin", pattern(5000, 2));
    ASSERT_EQ(fs_walk(volume, "\\grow.bin", &entry), FS_OK);
    ASSERT_EQ(d()->file_open(volume, &entry, &file), FS_OK);

    // Past the end: the gap reads back as zeros.
    ASSERT_EQ(d()->file_write(file, 20000, "END", 3, &done), FS_OK);
    ASSERT_EQ(d()->file_write(file, 100, "middle", 6, &done), FS_OK);
    d()->file_close(file);

    std::string data = read_file("\\grow.bin");

    ASSERT_EQ(data.size(), 20003u);
    EXPECT_EQ(data.substr(100, 6), "middle");
    EXPECT_EQ(data.substr(10000, 4), std::string(4, '\0'));
    EXPECT_EQ(data.substr(20000), "END");

    ASSERT_EQ(fs_walk(volume, "\\grow.bin", &entry), FS_OK);
    ASSERT_EQ(d()->file_open(volume, &entry, &file), FS_OK);
    ASSERT_EQ(d()->file_truncate(file, 700), FS_OK);
    d()->file_close(file);

    mount();

    data = read_file("\\grow.bin");
    EXPECT_EQ(data.size(), 700u);
    EXPECT_EQ(data.substr(100, 6), "middle");
    EXPECT_TRUE(fsck_clean()) << "the freed clusters are free";
}

TEST_P(FatWrite, RenameMoveAndRemove)
{
    fs_entry entry, target, renamed, dir1;

    ASSERT_EQ(fs_walk(volume, "\\README.TXT", &entry), FS_OK);
    ASSERT_EQ(d()->rename(volume, &entry, &root, "Read Me Now.txt", &renamed), FS_OK);
    EXPECT_EQ(read_file("\\Read Me Now.txt"), "Hello from DOS64\r\n");
    EXPECT_EQ(read_file("\\README.TXT"), "<not found>");

    // Changing only the case keeps the file.
    ASSERT_EQ(d()->rename(volume, &renamed, &root, "READ ME NOW.TXT", &renamed), FS_OK);
    EXPECT_EQ(read_file("\\read me now.txt"), "Hello from DOS64\r\n");

    // Moving a directory updates its "..".
    ASSERT_EQ(d()->create(volume, &root, "Target", FS_ATTR_DIRECTORY, &target), FS_OK);
    ASSERT_EQ(fs_walk(volume, "\\DIR1", &dir1), FS_OK);
    ASSERT_EQ(d()->rename(volume, &dir1, &target, "Moved", &renamed), FS_OK);
    EXPECT_EQ(read_file("\\Target\\Moved\\Nested Directory\\deep.txt"), "Deep inside.\r\n");
    EXPECT_EQ(read_file("\\Target\\Moved\\..\\..\\Long File Name.txt"), "A file with a long name.\r\n");

    // A directory cannot go inside itself.
    ASSERT_EQ(fs_walk(volume, "\\Target", &target), FS_OK);
    ASSERT_EQ(fs_walk(volume, "\\Target\\Moved", &entry), FS_OK);
    EXPECT_EQ(d()->rename(volume, &target, &entry, "Loop", &renamed), FS_NAME_INVALID);

    // Removing: files, then directories only once empty.
    ASSERT_EQ(fs_walk(volume, "\\BIG.BIN", &entry), FS_OK);
    EXPECT_EQ(d()->remove(volume, &entry), FS_OK);
    EXPECT_EQ(read_file("\\BIG.BIN"), "<not found>");
    ASSERT_EQ(fs_walk(volume, "\\Target", &entry), FS_OK);
    EXPECT_EQ(d()->remove(volume, &entry), FS_NOT_EMPTY);

    mount();

    EXPECT_EQ(read_file("\\Target\\Moved\\Nested Directory\\deep.txt"), "Deep inside.\r\n");
    EXPECT_TRUE(fsck_clean());
}

TEST_P(FatWrite, AttributesAndTimes)
{
    fs_entry entry;
    fs_time  when = {1999, 12, 31, 23, 59, 58, 0};

    ASSERT_EQ(fs_walk(volume, "\\README.TXT", &entry), FS_OK);
    ASSERT_EQ(d()->set_attributes(volume, &entry, FS_ATTR_READ_ONLY | FS_ATTR_HIDDEN), FS_OK);
    ASSERT_EQ(d()->set_times(volume, &entry, nullptr, &when, nullptr), FS_OK);

    mount();

    ASSERT_EQ(fs_walk(volume, "\\README.TXT", &entry), FS_OK);
    EXPECT_EQ(entry.attributes, FS_ATTR_READ_ONLY | FS_ATTR_HIDDEN);
    EXPECT_EQ(entry.modified.year, 1999);
    EXPECT_EQ(entry.modified.second, 58);
}

TEST_P(FatWrite, ReadOnlyDevices)
{
    fs_device  device = image.device(true);
    fs_volume *read_only;
    fs_entry   entry, top;

    ASSERT_EQ(fs_fat_driver.mount(&device, &read_only), FS_OK);
    read_only->driver->root(read_only, &top);
    EXPECT_EQ(read_only->driver->create(read_only, &top, "x.txt", 0, &entry), FS_READ_ONLY);
    fs_unmount(read_only);
}

TEST_P(FatWrite, LabelAndSerial)
{
    fs_volume_info info;

    EXPECT_EQ(d()->set_label(volume, "bad.label"), FS_NAME_INVALID);
    EXPECT_EQ(d()->set_label(volume, "twelve chars"), FS_NAME_INVALID);
    ASSERT_EQ(d()->set_label(volume, "Café Disk"), FS_OK);
    ASSERT_EQ(d()->set_serial(volume, 0xCAFEF00D), FS_OK);

    mount();

    ASSERT_EQ(d()->info(volume, &info), FS_OK);
    EXPECT_STREQ(info.label, "CAFÉ DISK");
    EXPECT_EQ(info.serial, 0xCAFEF00Du);

    // fsck.fat 4.2 refuses label bytes from 0x80 up, which DOS allows.
    ASSERT_EQ(d()->set_label(volume, "DOS64 TEST"), FS_OK);
    EXPECT_TRUE(fsck_clean()) << "the boot sector and its backup agree";

    ASSERT_EQ(d()->set_label(volume, ""), FS_OK);
    mount();
    ASSERT_EQ(d()->info(volume, &info), FS_OK);
    EXPECT_STREQ(info.label, "");

    // A label entry is created where there was none.
    ASSERT_EQ(d()->set_label(volume, "AGAIN"), FS_OK);
    mount();
    ASSERT_EQ(d()->info(volume, &info), FS_OK);
    EXPECT_STREQ(info.label, "AGAIN");
    EXPECT_TRUE(fsck_clean());
}

TEST_P(FatWrite, FreeCountAfterFlush)
{
    fs_volume_info before, after;

    ASSERT_EQ(d()->info(volume, &before), FS_OK);
    write_file(root, "BIG2.BIN", pattern(150000, 3));
    ASSERT_EQ(d()->flush(volume), FS_OK);

    mount();

    ASSERT_EQ(d()->info(volume, &after), FS_OK);
    EXPECT_EQ(after.free_clusters, before.free_clusters - (150000 + after.cluster_size - 1) / after.cluster_size);
    EXPECT_TRUE(fsck_clean()) << "FSInfo holds the right count";
}

namespace
{
/// The 32 bytes of the short entry named @p name (11 bytes, as on disk) in an image, or nullptr.
uint8_t *short_entry(Image &image, const char *name)
{
    for(size_t at = 0; at + 32 <= image.bytes.size(); at += 32)
        if(!std::memcmp(&image.bytes[at], name, 11)) return &image.bytes[at];

    return nullptr;
}
}  // namespace

TEST_P(FatWrite, DrdosPasswordsKeptAsDrdos6Writes)
{
    bool     fat32 = std::string(GetParam()) == "fat32.img";
    fs_entry entry, found, renamed;

    write_file(root, "R.TXT", "secret\r\n");
    ASSERT_EQ(fs_lookup(volume, &root, "R.TXT", &entry), FS_OK);

    if(fat32)
    {
        EXPECT_EQ(d()->set_drdos_password(volume, &entry, 0x4abb, 0x0DDD), FS_UNSUPPORTED);
        return;
    }

    // PASSWORD R.TXT /R:FPW on DR DOS 6.
    ASSERT_EQ(d()->set_drdos_password(volume, &entry, 0x4abb, 0x0DDD), FS_OK);

    uint8_t *e = short_entry(image, "R       TXT");

    ASSERT_NE(e, nullptr);
    EXPECT_EQ(e[11] & FS_ATTR_HIDDEN, FS_ATTR_HIDDEN);
    EXPECT_EQ(e[14] | e[15] << 8, 0x4abb);
    EXPECT_EQ(e[20] | e[21] << 8, 0x0DDD);

    mount();
    ASSERT_EQ(fs_lookup(volume, &root, "R.TXT", &found), FS_OK);
    EXPECT_EQ(found.drdos_rights, 0x0DDD);
    EXPECT_EQ(found.drdos_hash, 0x4abb);
    EXPECT_EQ(found.attributes & FS_ATTR_HIDDEN, 0) << "the hidden mark is not an attribute";

    // Changing the attributes and the creation time keeps the password.
    fs_time created = {2026, 12, 20, 10, 30, 0, 0};

    ASSERT_EQ(d()->set_attributes(volume, &found, FS_ATTR_ARCHIVE | FS_ATTR_READ_ONLY), FS_OK);
    ASSERT_EQ(d()->set_times(volume, &found, &created, nullptr, nullptr), FS_OK);

    e = short_entry(image, "R       TXT");
    EXPECT_EQ(e[11], FS_ATTR_ARCHIVE | FS_ATTR_READ_ONLY | FS_ATTR_HIDDEN);
    EXPECT_EQ(e[14] | e[15] << 8, 0x4abb);

    // So does renaming it.
    ASSERT_EQ(d()->rename(volume, &found, &root, "S.TXT", &renamed), FS_OK);
    EXPECT_EQ(renamed.drdos_rights, 0x0DDD);

    mount();
    ASSERT_EQ(fs_lookup(volume, &root, "S.TXT", &found), FS_OK);
    EXPECT_EQ(found.drdos_rights, 0x0DDD);
    EXPECT_EQ(found.drdos_hash, 0x4abb);
    EXPECT_EQ(read_file("\\S.TXT"), "secret\r\n");

    // PASSWORD S.TXT;FPW /N.
    ASSERT_EQ(d()->set_drdos_password(volume, &found, 0, 0), FS_OK);
    e = short_entry(image, "S       TXT");
    EXPECT_EQ(e[11] & FS_ATTR_HIDDEN, 0);
    EXPECT_EQ(e[14] | e[15] << 8 | e[20] | e[21] << 8, 0);

    // A file only hidden has no password.
    write_file(root, "H.TXT", "");
    ASSERT_EQ(fs_lookup(volume, &root, "H.TXT", &entry), FS_OK);
    ASSERT_EQ(d()->set_attributes(volume, &entry, FS_ATTR_HIDDEN), FS_OK);
    mount();
    ASSERT_EQ(fs_lookup(volume, &root, "H.TXT", &found), FS_OK);
    EXPECT_EQ(found.drdos_rights, 0);
    EXPECT_EQ(found.attributes & FS_ATTR_HIDDEN, FS_ATTR_HIDDEN);
    EXPECT_TRUE(fsck_clean());
}

TEST_P(FatWrite, CommitWritesTheEntryOfAnOpenFile)
{
    std::string data = pattern(5000, 3), more = pattern(3000, 4);
    fs_entry    entry, seen;
    fs_file    *file;
    size_t      done;

    ASSERT_EQ(d()->create(volume, &root, "COMMIT.BIN", 0, &entry), FS_OK);
    ASSERT_EQ(d()->file_open(volume, &entry, &file), FS_OK);
    ASSERT_EQ(d()->file_write(file, 0, data.data(), data.size(), &done), FS_OK);

    // Until the file is committed or closed, its entry says what the create wrote: empty, with no cluster.
    ASSERT_EQ(fs_walk(volume, "\\COMMIT.BIN", &seen), FS_OK);
    EXPECT_EQ(seen.size, 0u);
    EXPECT_EQ(seen.id, 0u);

    ASSERT_NE(d()->file_commit, nullptr);
    ASSERT_EQ(d()->file_commit(file), FS_OK);

    // Another open finds what was written, while the first stays open.
    EXPECT_EQ(read_file("\\COMMIT.BIN"), data);

    // The entry's bytes: the size, the first cluster, the archive mark and the time of the commit.
    const char name[] = "COMMIT  BIN";
    auto       at     = std::search(image.bytes.begin(), image.bytes.end(), name, name + 11);

    ASSERT_NE(at, image.bytes.end());

    const uint8_t *e     = &*at;
    uint32_t       first = (uint32_t)(e[26] | e[27] << 8);

    if(std::string(GetParam()) == "fat32.img") first |= (uint32_t)(e[20] | e[21] << 8) << 16;

    ASSERT_EQ(fs_walk(volume, "\\COMMIT.BIN", &seen), FS_OK);
    EXPECT_EQ((uint32_t)(e[28] | e[29] << 8 | e[30] << 16 | e[31] << 24), data.size());
    EXPECT_NE(first, 0u);
    EXPECT_EQ(first, seen.id);
    EXPECT_TRUE(e[11] & FS_ATTR_ARCHIVE);
    EXPECT_EQ(e[22] | e[23] << 8, 12 << 11 | 34 << 5 | 56 / 2);
    EXPECT_EQ(e[24] | e[25] << 8, (2026 - 1980) << 9 | 12 << 5 | 15);

    // Written again and committed again, the entry follows; a commit with nothing new writes nothing.
    ASSERT_EQ(d()->file_write(file, data.size(), more.data(), more.size(), &done), FS_OK);
    ASSERT_EQ(d()->file_commit(file), FS_OK);
    EXPECT_EQ(read_file("\\COMMIT.BIN"), data + more);

    int writes = image.writes;

    ASSERT_EQ(d()->file_commit(file), FS_OK);
    EXPECT_EQ(image.writes, writes);

    // A time set after the commit stays as the file closes with nothing new written, as on DOS.
    fs_time when = {1999, 12, 31, 23, 59, 58, 0};

    ASSERT_EQ(d()->set_times(volume, &seen, nullptr, &when, nullptr), FS_OK);
    d()->file_close(file);

    mount();

    ASSERT_EQ(fs_walk(volume, "\\COMMIT.BIN", &seen), FS_OK);
    EXPECT_EQ(seen.modified.year, 1999);
    EXPECT_EQ(read_file("\\COMMIT.BIN"), data + more);
    EXPECT_TRUE(fsck_clean());
}

TEST_P(FatWrite, CommitOfATruncatedFile)
{
    std::string data = pattern(9000, 5);
    fs_entry    entry;
    fs_file    *file;

    write_file(root, "SHRINK.BIN", data);
    ASSERT_EQ(fs_walk(volume, "\\SHRINK.BIN", &entry), FS_OK);
    ASSERT_EQ(d()->file_open(volume, &entry, &file), FS_OK);

    // Emptied, it has no cluster left; committed, its entry says so while it stays open.
    ASSERT_EQ(d()->file_truncate(file, 0), FS_OK);
    ASSERT_EQ(d()->file_commit(file), FS_OK);
    ASSERT_EQ(fs_walk(volume, "\\SHRINK.BIN", &entry), FS_OK);
    EXPECT_EQ(entry.size, 0u);
    EXPECT_EQ(entry.id, 0u);

    d()->file_close(file);
    EXPECT_TRUE(fsck_clean());
}

INSTANTIATE_TEST_SUITE_P(Images, FatWrite, ::testing::Values("fat12.img", "fat16.img", "fat32.img"));

TEST_P(FatWrite, FileExtentsFindTheData)
{
    fs_entry entry;
    fs_file *file;

    // A file extended after another was written behind it is two runs or more.
    std::string data = pattern(3000, 1), more = pattern(200000, 3);
    size_t      done;

    write_file(root, "A.BIN", data);
    write_file(root, "B.BIN", pattern(3000, 2));
    ASSERT_EQ(fs_walk(volume, "\\A.BIN", &entry), FS_OK);
    ASSERT_EQ(d()->file_open(volume, &entry, &file), FS_OK);
    ASSERT_EQ(d()->file_write(file, data.size(), more.data(), more.size(), &done), FS_OK);
    d()->file_close(file);
    data += more;
    ASSERT_EQ(fs_walk(volume, "\\A.BIN", &entry), FS_OK);
    ASSERT_EQ(d()->file_open(volume, &entry, &file), FS_OK);

    std::vector<fs_extent> extents;
    fs_extent              page[2];
    size_t                 count;

    // Two at a time, as a caller with a small buffer reads them.
    do
    {
        ASSERT_EQ(d()->file_extents(file, extents.size(), page, 2, &count), FS_OK);
        extents.insert(extents.end(), page, page + count);
    } while(count == 2);

    d()->file_close(file);
    EXPECT_GE(extents.size(), 2u);

    std::string raw;

    for(const fs_extent &e : extents)
        raw.append(reinterpret_cast<const char *>(image.bytes.data()) + e.sector * image.sector_size,
                   e.count * image.sector_size);

    ASSERT_GE(raw.size(), data.size());
    EXPECT_EQ(raw.substr(0, data.size()), data);
}

TEST(FatWriteLimits, FullDiskAndFullRoot)
{
    Image      image;
    fs_volume *volume;
    fs_entry   root, entry;

    std::string path = image_path("fat12.img");

    if(path.empty()) GTEST_SKIP();

    ASSERT_TRUE(image.load(path));

    fs_device device = image.device();

    ASSERT_EQ(fs_fat_driver.mount(&device, &volume), FS_OK);
    volume->driver->root(volume, &root);

    // A floppy's root holds 224 entries; short names take one each.
    fs_status status = FS_OK;
    int       made   = 0;

    for(int i = 0; i < 300 && status == FS_OK; i++)
    {
        char name[16];

        snprintf(name, sizeof(name), "F%d.TXT", i);
        status = volume->driver->create(volume, &root, name, 0, &entry);

        if(status == FS_OK) made++;
    }

    EXPECT_EQ(status, FS_NO_SPACE);
    EXPECT_GT(made, 200);

    // Filling the disk.
    fs_entry    many, big;
    fs_file    *file;
    size_t      done;
    std::string chunk(65536, 'x');

    ASSERT_EQ(fs_walk(volume, "\\many", &many), FS_OK);
    ASSERT_EQ(volume->driver->create(volume, &many, "huge.bin", 0, &big), FS_OK);
    ASSERT_EQ(volume->driver->file_open(volume, &big, &file), FS_OK);

    uint64_t offset = 0;

    while((status = volume->driver->file_write(file, offset, chunk.data(), chunk.size(), &done)) == FS_OK)
        offset += done;

    EXPECT_EQ(status, FS_NO_SPACE);
    volume->driver->file_close(file);
    fs_unmount(volume);
}