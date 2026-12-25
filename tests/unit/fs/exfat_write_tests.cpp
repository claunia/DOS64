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
 * @file exfat_write_tests.cpp
 * @brief Unit tests for writing exFAT volumes; the results are checked by remounting and by fsck.exfat.
 */

#include <algorithm>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "image.h"

namespace
{

class ExfatWrite : public ::testing::Test
{
protected:
    Image      image;
    fs_volume *volume = nullptr;
    fs_entry   root{};

    void SetUp() override
    {
        std::string path = image_path("exfat.img");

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
        if(volume)
        {
            ASSERT_EQ(volume->driver->flush(volume), FS_OK);
            fs_unmount(volume);
        }

        fs_device device = image.device();

        ASSERT_EQ(fs_exfat_driver.mount(&device, &volume), FS_OK);
        ASSERT_EQ(volume->driver->root(volume, &root), FS_OK);
    }

    /** Flushes and checks the image with fsck.exfat. */
    bool clean()
    {
        EXPECT_EQ(volume->driver->flush(volume), FS_OK);

        return fsck_exfat_clean(image);
    }

    const fs_driver *d() { return volume->driver; }

    static std::string pattern(size_t size, int seed)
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

    uint64_t free_clusters()
    {
        fs_volume_info info;

        EXPECT_EQ(d()->info(volume, &info), FS_OK);

        return info.free_clusters;
    }
};

}  // namespace

TEST_F(ExfatWrite, CreateWriteAndReadBack)
{
    std::string big = pattern(150000, 1), small = "Written by DOS64\r\n";

    write_file(root, "Created by DOS64.txt", small);
    write_file(root, "BIG2.BIN", big);
    write_file(root, "empty.txt", "");

    mount();

    EXPECT_EQ(read_file("\\Created by DOS64.txt"), small);
    EXPECT_EQ(read_file("\\CREATE~1.TXT"), small);
    EXPECT_EQ(read_file("\\big2.bin"), big);
    EXPECT_EQ(read_file("\\EMPTY.TXT"), "");
    EXPECT_EQ(read_file("\\README.TXT"), "Hello from DOS64\r\n") << "the existing files are untouched";
    EXPECT_TRUE(clean());
}

TEST_F(ExfatWrite, DirectoriesGrow)
{
    fs_entry folder, many;

    ASSERT_EQ(d()->create(volume, &root, "New Folder", FS_ATTR_DIRECTORY, &folder), FS_OK);

    // 200 sets of 5 entries fill eight clusters of the new directory; 100 more fill the root.
    for(int i = 0; i < 200; i++)
        write_file(folder, ("a rather long file name number " + std::to_string(i) + ".txt").c_str(), std::to_string(i));

    for(int i = 0; i < 100; i++) write_file(root, ("root file " + std::to_string(i)).c_str(), "r");

    ASSERT_EQ(fs_walk(volume, "\\many", &many), FS_OK);
    write_file(many, "one more.txt", "more");

    mount();

    EXPECT_EQ(read_file("\\New Folder\\a rather long file name number 0.txt"), "0");
    EXPECT_EQ(read_file("\\New Folder\\a rather long file name number 199.txt"), "199");
    EXPECT_EQ(read_file("\\root file 99"), "r");
    EXPECT_EQ(read_file("\\many\\one more.txt"), "more");
    EXPECT_EQ(read_file("\\many\\file number 100.txt"), "100");
    EXPECT_TRUE(clean());
}

TEST_F(ExfatWrite, FilesThatCannotStayContiguous)
{
    fs_entry one, two;
    fs_file *first, *second;
    size_t   done;

    ASSERT_EQ(d()->create(volume, &root, "one.bin", 0, &one), FS_OK);
    ASSERT_EQ(d()->create(volume, &root, "two.bin", 0, &two), FS_OK);
    ASSERT_EQ(d()->file_open(volume, &one, &first), FS_OK);
    ASSERT_EQ(d()->file_open(volume, &two, &second), FS_OK);

    std::string a = pattern(100000, 2), b = pattern(100000, 3);

    // Written in turns, each file's next cluster is taken by the other one.
    for(size_t at = 0; at < a.size(); at += 4096)
    {
        size_t part = std::min<size_t>(4096, a.size() - at);

        ASSERT_EQ(d()->file_write(first, at, a.data() + at, part, &done), FS_OK);
        ASSERT_EQ(d()->file_write(second, at, b.data() + at, part, &done), FS_OK);
    }

    d()->file_close(first);
    d()->file_close(second);

    mount();

    ASSERT_EQ(fs_walk(volume, "\\one.bin", &one), FS_OK);
    EXPECT_EQ(one.id >> 32, 0u) << "a FAT chain";
    EXPECT_EQ(read_file("\\one.bin"), a);
    EXPECT_EQ(read_file("\\two.bin"), b);
    EXPECT_TRUE(clean());
}

TEST_F(ExfatWrite, RunsOfClustersMoveInOneTransfer)
{
    // A file written at once into free space is in a row on the disk: reading it takes a few transfers, not one for
    // each cluster.
    std::string big     = pattern(150000, 3);
    int         written = image.writes;

    write_file(root, "RUN.BIN", big);
    EXPECT_LE(image.writes - written, 48) << "the bitmap's sectors once each, not for every cluster";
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
    EXPECT_TRUE(clean());
}

TEST_F(ExfatWrite, OverwriteExtendAndTruncate)
{
    fs_entry entry;
    fs_file *file;
    size_t   done;

    write_file(root, "grow.bin", pattern(5000, 4));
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

    uint64_t before = free_clusters();

    ASSERT_EQ(fs_walk(volume, "\\grow.bin", &entry), FS_OK);
    ASSERT_EQ(d()->file_open(volume, &entry, &file), FS_OK);
    ASSERT_EQ(d()->file_truncate(file, 700), FS_OK);
    d()->file_close(file);
    EXPECT_EQ(free_clusters(), before + 4) << "five clusters down to one";

    // Growing again leaves the valid data length: the new part reads as zeros.
    ASSERT_EQ(d()->file_open(volume, &entry, &file), FS_OK);
    ASSERT_EQ(d()->file_truncate(file, 30000), FS_OK);
    d()->file_close(file);

    mount();

    data = read_file("\\grow.bin");
    ASSERT_EQ(data.size(), 30000u);
    EXPECT_EQ(data.substr(100, 6), "middle");
    EXPECT_EQ(data.substr(700), std::string(29300, '\0'));
    EXPECT_TRUE(clean());
}

TEST_F(ExfatWrite, RenameMoveAndRemove)
{
    fs_entry entry, target, renamed, dir1;

    ASSERT_EQ(fs_walk(volume, "\\README.TXT", &entry), FS_OK);
    ASSERT_EQ(d()->rename(volume, &entry, &root, "Read Me Now, Please.txt", &renamed), FS_OK);
    EXPECT_EQ(read_file("\\Read Me Now, Please.txt"), "Hello from DOS64\r\n");
    EXPECT_EQ(read_file("\\README.TXT"), "<not found>");

    // Changing only the case keeps the file.
    ASSERT_EQ(d()->rename(volume, &renamed, &root, "READ ME NOW, PLEASE.TXT", &renamed), FS_OK);
    EXPECT_STREQ(renamed.name, "READ ME NOW, PLEASE.TXT");
    EXPECT_EQ(read_file("\\read me now, please.txt"), "Hello from DOS64\r\n");

    ASSERT_EQ(fs_walk(volume, "\\BIG.BIN", &entry), FS_OK);
    EXPECT_EQ(d()->rename(volume, &entry, &root, "Long File Name.TXT", &renamed), FS_EXISTS);

    // Moving a directory.
    ASSERT_EQ(d()->create(volume, &root, "Target", FS_ATTR_DIRECTORY, &target), FS_OK);
    ASSERT_EQ(fs_walk(volume, "\\DIR1", &dir1), FS_OK);
    ASSERT_EQ(d()->rename(volume, &dir1, &target, "Moved", &renamed), FS_OK);
    EXPECT_EQ(read_file("\\Target\\Moved\\Nested Directory\\deep.txt"), "Deep inside.\r\n");

    // A directory cannot go inside itself.
    fs_entry nested;

    ASSERT_EQ(fs_walk(volume, "\\Target", &target), FS_OK);
    ASSERT_EQ(fs_walk(volume, "\\Target\\Moved\\Nested Directory", &nested), FS_OK);
    EXPECT_EQ(d()->rename(volume, &target, &nested, "Loop", &renamed), FS_NAME_INVALID);
    EXPECT_EQ(d()->rename(volume, &target, &target, "Loop", &renamed), FS_NAME_INVALID);

    // Removing: files, then directories only once empty.
    uint64_t before = free_clusters();

    ASSERT_EQ(fs_walk(volume, "\\BIG.BIN", &entry), FS_OK);
    EXPECT_EQ(d()->remove(volume, &entry), FS_OK);
    EXPECT_EQ(read_file("\\BIG.BIN"), "<not found>");
    EXPECT_EQ(free_clusters(), before + 74) << "300000 bytes in 4096-byte clusters";
    EXPECT_EQ(d()->remove(volume, &target), FS_NOT_EMPTY);

    mount();

    EXPECT_EQ(read_file("\\Target\\Moved\\Nested Directory\\deep.txt"), "Deep inside.\r\n");
    EXPECT_TRUE(clean());
}

TEST_F(ExfatWrite, AttributesAndTimes)
{
    fs_entry entry;
    fs_time  when = {1999, 12, 31, 23, 59, 59, 50};

    ASSERT_EQ(fs_walk(volume, "\\README.TXT", &entry), FS_OK);
    ASSERT_EQ(d()->set_attributes(volume, &entry, FS_ATTR_READ_ONLY | FS_ATTR_HIDDEN), FS_OK);
    ASSERT_EQ(d()->set_times(volume, &entry, &when, &when, nullptr), FS_OK);

    mount();

    ASSERT_EQ(fs_walk(volume, "\\README.TXT", &entry), FS_OK);
    EXPECT_EQ(entry.attributes, FS_ATTR_READ_ONLY | FS_ATTR_HIDDEN);
    EXPECT_EQ(entry.modified.year, 1999);
    EXPECT_EQ(entry.modified.second, 59) << "with the 10 ms increment";
    EXPECT_EQ(entry.created.hundredths, 50);
    EXPECT_TRUE(clean());
}

TEST_F(ExfatWrite, LabelSerialAndDirtyFlag)
{
    fs_volume_info info;

    EXPECT_EQ(d()->set_label(volume, "twelve chars"), FS_NAME_INVALID);
    ASSERT_EQ(d()->set_label(volume, "Café Disk"), FS_OK);
    ASSERT_EQ(d()->set_serial(volume, 0xCAFEF00D), FS_OK);
    EXPECT_TRUE(image.bytes[106] & 2) << "VolumeDirty is set while changing";

    mount();

    EXPECT_FALSE(image.bytes[106] & 2) << "flush clears it";
    ASSERT_EQ(d()->info(volume, &info), FS_OK);
    EXPECT_STREQ(info.label, "Café Disk");
    EXPECT_EQ(info.serial, 0xCAFEF00Du);
    EXPECT_TRUE(clean()) << "both boot checksums match";

    ASSERT_EQ(d()->set_label(volume, ""), FS_OK);
    mount();
    ASSERT_EQ(d()->info(volume, &info), FS_OK);
    EXPECT_STREQ(info.label, "");
    EXPECT_TRUE(clean());
}

TEST_F(ExfatWrite, FullVolume)
{
    fs_entry big;
    fs_file *file;
    size_t   done;

    std::string chunk(65536, 'x');
    uint64_t    offset = 0;
    fs_status   status;

    ASSERT_EQ(d()->create(volume, &root, "huge.bin", 0, &big), FS_OK);
    ASSERT_EQ(d()->file_open(volume, &big, &file), FS_OK);

    while((status = d()->file_write(file, offset, chunk.data(), chunk.size(), &done)) == FS_OK) offset += done;

    EXPECT_EQ(status, FS_NO_SPACE);
    offset += done;
    d()->file_close(file);

    EXPECT_EQ(free_clusters(), 0u);
    EXPECT_EQ(d()->create(volume, &root, "Folder", FS_ATTR_DIRECTORY, &big), FS_NO_SPACE);

    mount();

    ASSERT_EQ(fs_walk(volume, "\\huge.bin", &big), FS_OK);
    EXPECT_EQ(big.size, offset);
    EXPECT_TRUE(clean());
}

/** The short name a directory listing gives an entry. */
static std::string short_name_of(fs_volume *volume, const char *directory, const char *name)
{
    fs_entry dir, entry;
    fs_dir  *list;

    if(fs_walk(volume, directory, &dir) != FS_OK) return "<no directory>";

    EXPECT_EQ(volume->driver->dir_open(volume, &dir, &list), FS_OK);

    std::string found = "<not found>";

    while(volume->driver->dir_read(list, &entry) == FS_OK)
        if(std::string(entry.name) == name) found = entry.short_name;

    volume->driver->dir_close(list);

    return found;
}

TEST_F(ExfatWrite, ShortNamesStayPut)
{
    fs_entry created, entry;

    EXPECT_EQ(short_name_of(volume, "\\", "Long File Name.txt"), "LONGFI~1.TXT");
    ASSERT_EQ(d()->create(volume, &root, "Long File Number.txt", 0, &created), FS_OK);
    EXPECT_STREQ(created.short_name, "LONGFI~2.TXT");

    // Removing the first one does not move the second one's name, not even after mounting again.
    ASSERT_EQ(fs_walk(volume, "\\Long File Name.txt", &entry), FS_OK);
    ASSERT_EQ(d()->remove(volume, &entry), FS_OK);
    mount();
    EXPECT_EQ(short_name_of(volume, "\\", "Long File Number.txt"), "LONGFI~2.TXT");
    EXPECT_EQ(fs_walk(volume, "\\LONGFI~2.TXT", &entry), FS_OK);

    // The freed name goes to the next entry that needs one.
    ASSERT_EQ(d()->create(volume, &root, "Long File Nonsense.txt", 0, &created), FS_OK);
    EXPECT_STREQ(created.short_name, "LONGFI~1.TXT");

    // The file keeping the names is not listed, and its name is taken.
    EXPECT_EQ(short_name_of(volume, "\\", ".dos64-shortnames"), "<not found>");
    EXPECT_EQ(d()->create(volume, &root, ".DOS64-SHORTNAMES", 0, &created), FS_EXISTS);
    EXPECT_TRUE(clean());
}

TEST_F(ExfatWrite, RenamedShortNames)
{
    fs_entry entry, renamed, target;

    ASSERT_EQ(d()->create(volume, &root, "Long File Number.txt", 0, &entry), FS_OK);
    ASSERT_EQ(fs_walk(volume, "\\Long File Number.txt", &entry), FS_OK);

    // Only the case: the short name stays.
    ASSERT_EQ(d()->rename(volume, &entry, &root, "LONG FILE NUMBER.TXT", &renamed), FS_OK);
    EXPECT_STREQ(renamed.short_name, "LONGFI~2.TXT");

    // Another name: a new short name, as on Windows.
    ASSERT_EQ(d()->rename(volume, &renamed, &root, "Something Else.txt", &renamed), FS_OK);
    EXPECT_STREQ(renamed.short_name, "SOMETH~1.TXT");

    // Into another directory: the name leaves the first one's file and gets one in the other.
    ASSERT_EQ(d()->create(volume, &root, "Target", FS_ATTR_DIRECTORY, &target), FS_OK);
    ASSERT_EQ(d()->rename(volume, &renamed, &target, "Long File Name.txt", &renamed), FS_OK);
    EXPECT_STREQ(renamed.short_name, "LONGFI~1.TXT");

    mount();

    EXPECT_EQ(short_name_of(volume, "\\Target", "Long File Name.txt"), "LONGFI~1.TXT");
    EXPECT_EQ(short_name_of(volume, "\\", "Long File Name.txt"), "LONGFI~1.TXT") << "the root's own is untouched";
    EXPECT_EQ(short_name_of(volume, "\\", "Something Else.txt"), "<not found>");
    EXPECT_TRUE(clean());
}

TEST_F(ExfatWrite, DirectoriesWithOnlyTheirNamesFileAreEmpty)
{
    fs_entry folder, file;
    uint64_t before = free_clusters();

    ASSERT_EQ(d()->create(volume, &root, "Folder", FS_ATTR_DIRECTORY, &folder), FS_OK);
    ASSERT_EQ(d()->create(volume, &folder, "a long file name.txt", 0, &file), FS_OK);
    EXPECT_EQ(short_name_of(volume, "\\Folder", "a long file name.txt"), "ALONGF~1.TXT");
    EXPECT_EQ(d()->remove(volume, &folder), FS_NOT_EMPTY);

    ASSERT_EQ(fs_walk(volume, "\\Folder\\a long file name.txt", &file), FS_OK);
    ASSERT_EQ(d()->remove(volume, &file), FS_OK);
    ASSERT_EQ(fs_walk(volume, "\\Folder", &folder), FS_OK);
    EXPECT_EQ(d()->remove(volume, &folder), FS_OK) << "only the short name file is left";
    EXPECT_EQ(short_name_of(volume, "\\", "Folder"), "<not found>");

    // The root's own short name file may have been made meanwhile.
    EXPECT_GE(free_clusters() + 1, before);
    EXPECT_TRUE(clean());
}

TEST_F(ExfatWrite, ReadOnlyDevices)
{
    fs_device  device = image.device(true);
    fs_volume *read_only;
    fs_entry   top, entry;

    ASSERT_EQ(fs_exfat_driver.mount(&device, &read_only), FS_OK);
    read_only->driver->root(read_only, &top);
    EXPECT_EQ(read_only->driver->create(read_only, &top, "x.txt", 0, &entry), FS_READ_ONLY);
    fs_unmount(read_only);
}

TEST_F(ExfatWrite, FileExtentsFindTheData)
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

TEST_F(ExfatWrite, CommitWritesTheEntrySetOfAnOpenFile)
{
    std::string data = pattern(5000, 6);
    fs_entry    entry, seen;
    fs_file    *file;
    size_t      done;

    ASSERT_EQ(d()->create(volume, &root, "commit.bin", 0, &entry), FS_OK);
    ASSERT_EQ(d()->file_open(volume, &entry, &file), FS_OK);
    ASSERT_EQ(d()->file_write(file, 0, data.data(), data.size(), &done), FS_OK);

    // Grown past what was written: the valid data length stays where the data ends.
    ASSERT_EQ(d()->file_truncate(file, 30000), FS_OK);

    // Until the file is committed or closed, its entry set says what the create wrote: empty.
    ASSERT_EQ(fs_walk(volume, "\\commit.bin", &seen), FS_OK);
    EXPECT_EQ(seen.size, 0u);

    ASSERT_NE(d()->file_commit, nullptr);
    ASSERT_EQ(d()->file_commit(file), FS_OK);

    // Another open finds what was written, while the first stays open.
    std::string read = read_file("\\commit.bin");

    ASSERT_EQ(read.size(), 30000u);
    EXPECT_EQ(read.substr(0, data.size()), data);
    EXPECT_EQ(read.substr(data.size()), std::string(30000 - data.size(), '\0'));

    // The set's bytes: its file name entry, led by its stream extension and its file entry.
    const uint8_t name[] = {0xC1, 0, 'c', 0, 'o', 0, 'm', 0, 'm', 0, 'i', 0, 't', 0, '.', 0, 'b', 0, 'i', 0, 'n', 0};
    auto          at     = std::search(image.bytes.begin(), image.bytes.end(), name, name + sizeof(name));

    ASSERT_NE(at, image.bytes.end());
    ASSERT_GE(at - image.bytes.begin(), 64);

    const uint8_t *e      = &*at - 64;
    const uint8_t *stream = e + 32;
    auto           get    = [](const uint8_t *p, int bytes)
    {
        uint64_t value = 0;

        for(int i = bytes - 1; i >= 0; i--) value = value << 8 | p[i];

        return value;
    };

    ASSERT_EQ(e[0], 0x85);
    ASSERT_EQ(stream[0], 0xC0);
    EXPECT_EQ(get(stream + 8, 8), data.size()) << "the valid data length";
    EXPECT_EQ(get(stream + 24, 8), 30000u) << "the data length";
    EXPECT_NE(get(stream + 20, 4), 0u) << "the first cluster";

    ASSERT_EQ(fs_walk(volume, "\\commit.bin", &seen), FS_OK);
    EXPECT_EQ(get(stream + 20, 4), (uint32_t)seen.id) << "the id holds the first cluster in its low half";
    EXPECT_EQ(seen.size, 30000u);
    EXPECT_TRUE(get(e + 4, 2) & FS_ATTR_ARCHIVE);
    EXPECT_EQ(get(e + 12, 4), (uint64_t)((2026 - 1980) << 25 | 12 << 21 | 15 << 16 | 12 << 11 | 34 << 5 | 56 / 2))
        << "modified at the commit";

    // The set's checksum, over every entry but its own two bytes.
    uint16_t checksum = 0;

    for(int i = 0; i < 32 * (1 + e[1]); i++)
        if(i != 2 && i != 3) checksum = (uint16_t)(((checksum & 1) ? 0x8000 : 0) + (checksum >> 1) + e[i]);

    EXPECT_EQ(get(e + 2, 2), checksum);

    // A commit with nothing new writes nothing.
    int writes = image.writes;

    ASSERT_EQ(d()->file_commit(file), FS_OK);
    EXPECT_EQ(image.writes, writes);

    d()->file_close(file);

    mount();

    read = read_file("\\commit.bin");
    ASSERT_EQ(read.size(), 30000u);
    EXPECT_EQ(read.substr(0, data.size()), data);
    EXPECT_TRUE(clean());
}