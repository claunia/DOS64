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
 * @file check_tests.cpp
 * @brief Unit tests for checking FAT and exFAT volumes.
 */

#include <cstring>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <fs/check.h>
#include <fs/format.h>

#include "image.h"

namespace
{

/** A volume formatted and filled for checking: files, a hidden file and a subdirectory with a file in it. */
struct Volume
{
    Image                    image;
    fs_check_report          report{};
    std::vector<std::string> problems, paths;

    Volume(uint64_t bytes, bool exfat, uint32_t fat_type = 0)
    {
        image.bytes.assign(bytes, 0);

        fs_device device = image.device();

        if(exfat)
        {
            fs_exfat_format_options options{};

            options.label = "CHECKED";
            EXPECT_EQ(fs_exfat_format(&device, &options), FS_OK);
        }
        else
        {
            fs_fat_format_options options{};

            options.type  = fat_type;
            options.label = "CHECKED";
            EXPECT_EQ(fs_fat_format(&device, &options), FS_OK);
        }

        fs_volume *volume;
        fs_entry   root, sub;

        EXPECT_EQ(fs_mount(&device, (const fs_driver *const[]){&fs_fat_driver, &fs_exfat_driver, nullptr}, &volume),
                  FS_OK);
        volume->driver->root(volume, &root);
        write(volume, root, "A.TXT", 5000, 0);
        write(volume, root, "B.TXT", 3000, 0);
        write(volume, root, "H.SYS", 100, FS_ATTR_HIDDEN);
        EXPECT_EQ(volume->driver->create(volume, &root, "SUB", FS_ATTR_DIRECTORY, &sub), FS_OK);
        write(volume, sub, "C.TXT", 100, 0);

        if(volume->driver->flush) volume->driver->flush(volume);

        fs_unmount(volume);
    }

    static void write(fs_volume *volume, const fs_entry &directory, const char *name, size_t size, uint8_t attributes)
    {
        fs_entry    entry;
        fs_file    *file;
        size_t      done;
        std::string data(size, 'x');

        ASSERT_EQ(volume->driver->create(volume, &directory, name, attributes, &entry), FS_OK);
        ASSERT_EQ(volume->driver->file_open(volume, &entry, &file), FS_OK);
        ASSERT_EQ(volume->driver->file_write(file, 0, data.data(), size, &done), FS_OK);
        volume->driver->file_close(file);
    }

    /** Adds a file in the root directory, mounting the volume again. */
    void add_file(const char *name, size_t size)
    {
        fs_device  device = image.device();
        fs_volume *volume;
        fs_entry   root;

        ASSERT_EQ(fs_mount(&device, (const fs_driver *const[]){&fs_fat_driver, &fs_exfat_driver, nullptr}, &volume),
                  FS_OK);
        volume->driver->root(volume, &root);
        write(volume, root, name, size, 0);

        if(volume->driver->flush) volume->driver->flush(volume);

        fs_unmount(volume);
    }

    fs_status check()
    {
        fs_device          device = image.device(true);
        fs_check_callbacks callbacks{};

        problems.clear();
        paths.clear();
        callbacks.context = this;
        callbacks.problem = [](void *context, fs_check_area, const char *path, const char *text)
        { static_cast<Volume *>(context)->problems.push_back(std::string(path) + " " + text); };
        callbacks.file = [](void *context, const char *path, uint8_t, uint64_t, uint32_t)
        { static_cast<Volume *>(context)->paths.push_back(path); };

        return fs_check(&device, &report, &callbacks);
    }

    uint32_t word(size_t at) const { return image.bytes[at] | image.bytes[at + 1] << 8; }

    uint32_t dword(size_t at) const { return word(at) | word(at + 2) << 16; }

    void put16(size_t at, uint32_t v)
    {
        image.bytes[at]     = (uint8_t)v;
        image.bytes[at + 1] = (uint8_t)(v >> 8);
    }

    // FAT16 layout, from the boot sector.
    size_t fat(int copy) const { return (word(14) + (size_t)copy * word(22)) * 512; }

    size_t root() const { return (word(14) + (size_t)image.bytes[16] * word(22)) * 512; }

    /** The root directory entry of an 8.3 name, given as 11 characters. */
    size_t entry(const char *name) const
    {
        for(size_t at = root(); at < root() + word(17) * 32; at += 32)
            if(!std::memcmp(&image.bytes[at], name, 11)) return at;

        return 0;
    }

    void set_fat16(uint32_t cluster, uint32_t value)
    {
        for(int copy = 0; copy < image.bytes[16]; copy++) put16(fat(copy) + cluster * 2, value);
    }
};

bool has_problem(const Volume &v, const char *text)
{
    for(const std::string &p : v.problems)
        if(p.find(text) != std::string::npos) return true;

    return false;
}

}  // namespace

TEST(FsCheck, CleanFat16)
{
    Volume v(32 << 20, false, 16);

    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_STREQ(v.report.type, "FAT16");
    EXPECT_STREQ(v.report.label, "CHECKED");
    EXPECT_EQ(v.report.errors, 0u);
    EXPECT_EQ(v.report.files, 3u);
    EXPECT_EQ(v.report.hidden_files, 1u);
    EXPECT_EQ(v.report.directories, 1u);
    EXPECT_EQ(v.report.lost_clusters, 0u);
    EXPECT_GT(v.report.free_clusters, 0u);
    EXPECT_EQ(v.report.label_time.year, 2026);
    EXPECT_EQ(v.paths.size(), 5u);
    EXPECT_EQ(v.paths.back(), "\\SUB\\C.TXT");
}

TEST(FsCheck, CleanFat12AndFat32)
{
    Volume floppy(1474560, false, 12), large(300 << 20, false, 32);

    ASSERT_EQ(floppy.check(), FS_OK);
    EXPECT_STREQ(floppy.report.type, "FAT12");
    EXPECT_EQ(floppy.report.errors, 0u);
    ASSERT_EQ(large.check(), FS_OK);
    EXPECT_STREQ(large.report.type, "FAT32");
    EXPECT_EQ(large.report.errors, 0u);
    EXPECT_EQ(large.report.files, 3u);
}

TEST(FsCheck, LostClusters)
{
    Volume v(32 << 20, false, 16);

    // A chain of two clusters no file holds.
    v.set_fat16(3000, 3001);
    v.set_fat16(3001, 0xFFFF);

    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_EQ(v.report.lost_clusters, 2u);
    EXPECT_EQ(v.report.lost_chains, 1u);
    EXPECT_TRUE(has_problem(v, "lost clusters"));
}

TEST(FsCheck, CrossLinkedFiles)
{
    Volume v(32 << 20, false, 16);
    size_t a = v.entry("A       TXT"), b = v.entry("B       TXT");

    ASSERT_NE(a, 0u);
    ASSERT_NE(b, 0u);

    // B starts where A does: they share clusters, and B's own are lost.
    v.put16(b + 26, v.word(a + 26));

    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_EQ(v.report.cross_linked, 1u);
    EXPECT_TRUE(has_problem(v, "\\B.TXT is cross-linked"));
    EXPECT_GT(v.report.lost_clusters, 0u);
}

TEST(FsCheck, SizeAndFatCopies)
{
    Volume v(32 << 20, false, 16);
    size_t a = v.entry("A       TXT");

    v.put16(a + 28, 100);
    v.image.bytes[v.fat(1) + 1000] ^= 0xFF;

    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_TRUE(has_problem(v, "\\A.TXT has a size that does not match its allocation"));
    EXPECT_TRUE(has_problem(v, "FAT copies that differ"));
}

TEST(FsCheck, InvalidCluster)
{
    Volume v(32 << 20, false, 16);
    size_t a = v.entry("A       TXT");

    v.set_fat16(v.word(a + 26), 1);

    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_TRUE(has_problem(v, "\\A.TXT has a chain that ends in a free cluster"));
}

TEST(FsCheck, LongNames)
{
    Volume v(32 << 20, false, 16);

    v.add_file("A long file name.txt", 10);
    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_EQ(v.report.errors, 0u) << (v.problems.empty() ? "" : v.problems[0]);

    // The long name's first piece, then its short entry: a changed checksum no longer matches.
    size_t piece = 0;

    for(size_t at = v.root(); at < v.root() + v.word(17) * 32 && !piece; at += 32)
        if(v.image.bytes[at + 11] == 0x0F && (v.image.bytes[at] & 0x40)) piece = at;

    ASSERT_NE(piece, 0u);
    v.image.bytes[piece + 13] ^= 0x01;

    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_TRUE(has_problem(v, "long-name entries with different checksums") ||
                has_problem(v, "belongs to another short name"));
    EXPECT_EQ(v.report.area_errors[FS_AREA_DIRECTORIES], v.report.errors);
}

TEST(FsCheck, EntryNamesAndDates)
{
    Volume v(32 << 20, false, 16);
    size_t a = v.entry("A       TXT"), b = v.entry("B       TXT");

    v.image.bytes[a + 1] = '*';
    std::memcpy(&v.image.bytes[b], "H       SYS", 11);
    v.put16(b + 24, v.word(b + 24) | 0x1E0);  // Month 15

    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_TRUE(has_problem(v, "character DOS forbids"));
    EXPECT_TRUE(has_problem(v, "same name as another entry"));
    EXPECT_TRUE(has_problem(v, "invalid date"));
}

TEST(FsCheck, DotEntries)
{
    Volume v(32 << 20, false, 16);
    size_t sub = v.entry("SUB        ");

    ASSERT_NE(sub, 0u);

    // The second entry of SUB, "..", made to point at SUB itself.
    size_t dotdot = (size_t)(v.word(14) + v.image.bytes[16] * v.word(22)) * 512 + v.word(17) * 32 +
                    (v.word(sub + 26) - 2) * (size_t)v.image.bytes[13] * 512 + 32;

    ASSERT_EQ(std::memcmp(&v.image.bytes[dotdot], "..         ", 11), 0);
    v.put16(dotdot + 26, v.word(sub + 26));

    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_TRUE(has_problem(v, "\\SUB has a \"..\" entry that points elsewhere"));
}

TEST(FsCheck, FatHeader)
{
    Volume v(32 << 20, false, 16);

    // Not unmounted cleanly, and a media byte that disagrees with the boot sector.
    v.image.bytes[v.fat(0) + 3] &= 0x7F;
    v.image.bytes[v.fat(1) + 3] &= 0x7F;
    v.image.bytes[v.fat(0)] = 0xF0;
    v.image.bytes[v.fat(1)] = 0xF0;

    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_TRUE(has_problem(v, "not unmounted cleanly"));
    EXPECT_TRUE(has_problem(v, "does not give the media"));
    EXPECT_EQ(v.report.area_errors[FS_AREA_FAT], 2u);
}

TEST(FsCheck, Fat32BootAndFsinfo)
{
    Volume v(300 << 20, false, 32);

    ASSERT_EQ(v.check(), FS_OK);
    ASSERT_EQ(v.report.errors, 0u);

    // FSInfo's free count, and the backup boot sector.
    size_t fsinfo = v.word(48) * 512, backup = v.word(50) * 512;

    v.put16(fsinfo + 488, 12345);
    v.image.bytes[backup + 3] ^= 0x20;

    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_TRUE(has_problem(v, "free cluster count in FSInfo"));
    EXPECT_TRUE(has_problem(v, "backup boot sector"));
    EXPECT_EQ(v.report.area_errors[FS_AREA_BOOT], 2u);
}

namespace
{

/** exFAT's layout: the cluster heap and the root directory, from the boot sector. */
struct ExfatLayout
{
    const Volume &v;

    uint32_t cluster_size() const { return 512u << v.image.bytes[109]; }

    size_t cluster(uint32_t n) const { return v.dword(88) * 512ull + (n - 2) * (size_t)cluster_size(); }

    /** The first entry of @p type in the root directory. */
    size_t root_entry(uint8_t type) const
    {
        size_t root = cluster(v.dword(96));

        for(size_t at = root; at < root + cluster_size(); at += 32)
            if(v.image.bytes[at] == type) return at;

        return 0;
    }
};

}  // namespace

TEST(FsCheck, CleanExfat)
{
    Volume v(64 << 20, true);

    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_STREQ(v.report.type, "exFAT");
    EXPECT_STREQ(v.report.label, "CHECKED");
    EXPECT_EQ(v.report.errors, 0u) << (v.problems.empty() ? "" : v.problems[0]);
    EXPECT_EQ(v.report.files, 3u);

    // H.SYS, and the hidden file of short names DOS64 keeps in each directory it changes (D016).
    EXPECT_EQ(v.report.hidden_files, 3u);
    EXPECT_EQ(v.report.directories, 1u);
}

TEST(FsCheck, ExfatChecksumAndBitmap)
{
    Volume      v(64 << 20, true);
    ExfatLayout layout{v};
    size_t      file   = layout.root_entry(0x85);
    size_t      bitmap = layout.root_entry(0x81);

    ASSERT_NE(file, 0u);
    ASSERT_NE(bitmap, 0u);

    // A changed name breaks its set's checksum.
    v.image.bytes[file + 64 + 2] ^= 0x01;

    // A cluster marked in use that nothing holds is lost.
    size_t   bits = layout.cluster(v.dword(bitmap + 20));
    uint32_t last = v.dword(92) - 1;

    v.image.bytes[bits + last / 8] |= (uint8_t)(1 << last % 8);

    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_TRUE(has_problem(v, "wrong checksum"));
    EXPECT_EQ(v.report.lost_clusters, 1u);
}

TEST(FsCheck, ExfatBootUpcaseAndHash)
{
    Volume      v(64 << 20, true);
    ExfatLayout layout{v};
    size_t      upcase = layout.root_entry(0x82), file = layout.root_entry(0x85);

    ASSERT_NE(upcase, 0u);
    ASSERT_NE(file, 0u);

    // A byte of boot code changes the boot region's checksum, and no longer matches the backup.
    v.image.bytes[200] ^= 0xFF;
    v.image.bytes[layout.cluster(v.dword(upcase + 20)) + 10] ^= 0x01;
    v.put16(file + 32 + 4, v.word(file + 32 + 4) ^ 0x1234);

    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_TRUE(has_problem(v, "boot region with a wrong checksum"));
    EXPECT_TRUE(has_problem(v, "backup boot region that differs"));
    EXPECT_TRUE(has_problem(v, "up-case table with a wrong checksum"));
    EXPECT_TRUE(has_problem(v, "name hash"));
}

/** The test images made by mkfs.fat and Linux's exFAT driver: what other systems make must check clean. */
class FsCheckImages : public ::testing::TestWithParam<const char *>
{
};

TEST_P(FsCheckImages, AreClean)
{
    std::string path = image_path(GetParam());
    Image       image;

    if(path.empty() || !image.load(path)) GTEST_SKIP() << "test images were not built";

    fs_device          device = image.device(true);
    fs_check_report    report;
    std::string        first;
    fs_check_callbacks callbacks{};

    callbacks.context = &first;
    callbacks.problem = [](void *context, fs_check_area, const char *path, const char *text)
    {
        auto *s = static_cast<std::string *>(context);

        if(s->empty()) *s = std::string(path) + " " + text;
    };

    ASSERT_EQ(fs_check(&device, &report, &callbacks), FS_OK);
    EXPECT_EQ(report.errors, 0u) << first;
    EXPECT_GT(report.files, 0u);
}

INSTANTIATE_TEST_SUITE_P(LinuxImages, FsCheckImages,
                         ::testing::Values("fat12.img", "fat16.img", "fat32.img", "exfat.img"));

TEST(FsCheck, ProgressAndStopping)
{
    Volume v(32 << 20, false, 16);

    struct Seen
    {
        int  last_area = -1;
        bool ordered   = true;
        int  calls     = 0;
        int  stop_in   = -1;
    } seen;

    fs_device          device = v.image.device(true);
    fs_check_report    report;
    fs_check_callbacks callbacks{};

    callbacks.context  = &seen;
    callbacks.progress = [](void *context, fs_check_area area, uint64_t done, uint64_t total) -> bool
    {
        auto *s = static_cast<Seen *>(context);

        if((int)area < s->last_area || done > total) s->ordered = false;

        s->last_area = (int)area;
        s->calls++;
        return (int)area != s->stop_in;
    };

    ASSERT_EQ(fs_check(&device, &report, &callbacks), FS_OK);
    EXPECT_TRUE(seen.ordered);
    EXPECT_EQ(seen.last_area, FS_AREA_FREE_SPACE);
    EXPECT_GT(seen.calls, 5);

    // Stopped in the directories, the check ends there.
    seen         = Seen{};
    seen.stop_in = FS_AREA_DIRECTORIES;
    EXPECT_EQ(fs_check(&device, &report, &callbacks), FS_END);
    EXPECT_EQ(seen.last_area, FS_AREA_DIRECTORIES);
}

TEST(FsCheck, Surface)
{
    for(bool exfat : {false, true})
    {
        Volume     v(exfat ? 64 << 20 : 32 << 20, exfat, 16);
        fs_surface surface;

        if(!exfat) v.set_fat16(3000, 0xFFF7);

        ASSERT_EQ(v.check(), FS_OK);

        fs_device device = v.image.device(true);

        ASSERT_EQ(fs_surface_open(&device, &surface), FS_OK) << exfat;
        EXPECT_EQ(surface.clusters, v.report.clusters);

        uint64_t used = 0, bad = 0;

        for(uint32_t cluster = 2; cluster < surface.clusters + 2; cluster++)
        {
            used += fs_surface_bit(surface.used, cluster);
            bad += fs_surface_bit(surface.bad, cluster);
        }

        EXPECT_EQ(used, v.report.clusters - v.report.free_clusters - v.report.bad_clusters) << exfat;
        EXPECT_EQ(bad, exfat ? 0u : 1u);
        EXPECT_GT(surface.data_start, 0u);
        fs_surface_close(&device, &surface);
    }
}

TEST(FsCheck, NotAFilesystem)
{
    Image           image;
    fs_check_report report;

    image.bytes.assign(1 << 20, 0);

    fs_device device = image.device(true);

    EXPECT_EQ(fs_check(&device, &report, nullptr), FS_NOT_FS);
}