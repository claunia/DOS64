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
#include <map>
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

    /** The sectors the repairs gave to the saving callback, with what they held. */
    std::vector<std::pair<uint64_t, std::vector<uint8_t>>> saved;
    std::vector<std::string>                               fixes;

    /** Checks the volume, repairing what can be the way @p choice says, and remembering what was changed. */
    fs_status repair(fs_fix_choice choice = FS_FIX_REPAIR)
    {
        fs_device          device = image.device();
        fs_check_callbacks callbacks{};

        repair_choice     = choice;
        callbacks.context = this;
        callbacks.fix     = [](void *context, fs_check_area, const char *path, const char *problem, const char *,
                               const char *) -> fs_fix_choice
        {
            auto *self = static_cast<Volume *>(context);

            self->fixes.push_back(std::string(path) + " " + problem);
            return self->repair_choice;
        };
        callbacks.unreadable = unreadable.empty() ? nullptr : unreadable.data();
        callbacks.saving     = [](void *context, uint64_t sector, const void *data, uint32_t size)
        {
            auto *self  = static_cast<Volume *>(context);
            auto *bytes = static_cast<const uint8_t *>(data);

            self->saved.push_back({sector, std::vector<uint8_t>(bytes, bytes + size)});
        };

        return fs_check(&device, &report, &callbacks);
    }

    fs_fix_choice repair_choice = FS_FIX_REPAIR;

    /** The clusters a surface scan could not read, as given to fs_check; empty for none. */
    std::vector<uint8_t> unreadable;

    void set_unreadable(uint32_t cluster)
    {
        if(unreadable.empty()) unreadable.assign(1 << 16, 0);

        unreadable[(cluster - 2) / 8] |= (uint8_t)(1 << (cluster - 2) % 8);
    }

    fs_status check()
    {
        fs_device          device = image.device(true);
        fs_check_callbacks callbacks{};

        problems.clear();
        paths.clear();
        callbacks.context    = this;
        callbacks.unreadable = unreadable.empty() ? nullptr : unreadable.data();
        callbacks.problem    = [](void *context, fs_check_area, const char *path, const char *text)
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

namespace
{

/** Repairs @p v, then checks that nothing is left to repair, and that fsck.fat agrees. */
void expect_repaired(Volume &v, fs_fix_choice choice = FS_FIX_REPAIR)
{
    ASSERT_EQ(v.repair(choice), FS_OK);
    EXPECT_GT(v.report.fixed, 0u);
    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_EQ(v.report.errors, 0u) << (v.problems.empty() ? "" : v.problems[0]);
    EXPECT_TRUE(fsck_fat_clean(v.image));
}

}  // namespace

TEST(FsRepair, LostClustersBecomeFiles)
{
    Volume v(32 << 20, false, 16);

    v.set_fat16(3000, 3001);
    v.set_fat16(3001, 0xFFFF);
    expect_repaired(v);

    // The chain is FILE0000.CHK, two clusters long.
    size_t file = v.entry("FILE0000CHK");

    ASSERT_NE(file, 0u);
    EXPECT_EQ(v.word(file + 26), 3000u);
    EXPECT_EQ(v.dword(file + 28), 2u * v.report.cluster_size);
}

TEST(FsRepair, LostClustersFreed)
{
    Volume v(32 << 20, false, 16);

    v.set_fat16(3000, 3001);
    v.set_fat16(3001, 0xFFFF);
    expect_repaired(v, FS_FIX_OTHER);
    EXPECT_EQ(v.entry("FILE0000CHK"), 0u);
    EXPECT_EQ(v.word(v.fat(1) + 3000 * 2), 0u);
}

TEST(FsRepair, CrossLinkedFilesGetCopies)
{
    Volume v(32 << 20, false, 16);
    size_t a = v.entry("A       TXT"), b = v.entry("B       TXT");

    v.put16(b + 26, v.word(a + 26));
    expect_repaired(v);

    // B now has clusters of its own, a copy of A's; its old ones became a file of their own.
    EXPECT_NE(v.word(b + 26), v.word(a + 26));
    EXPECT_NE(v.entry("FILE0000CHK"), 0u);
}

TEST(FsRepair, CrossLinkedFilesCut)
{
    Volume v(32 << 20, false, 16);
    size_t a = v.entry("A       TXT"), b = v.entry("B       TXT");

    v.put16(b + 26, v.word(a + 26));
    expect_repaired(v, FS_FIX_OTHER);
    EXPECT_EQ(v.word(b + 26), 0u);
    EXPECT_EQ(v.dword(b + 28), 0u);
}

TEST(FsRepair, SizesFatsAndHeader)
{
    Volume v(32 << 20, false, 16);
    size_t a = v.entry("A       TXT");

    v.put16(a + 28, 100);
    v.image.bytes[v.fat(1) + 1000] ^= 0xFF;
    v.image.bytes[v.fat(0) + 3] &= 0x7F;
    v.image.bytes[v.fat(0)] = 0xF0;
    expect_repaired(v);

    EXPECT_EQ(v.dword(a + 28), 100u);
    EXPECT_EQ(std::memcmp(&v.image.bytes[v.fat(0)], &v.image.bytes[v.fat(1)], v.word(22) * 512), 0);
}

TEST(FsRepair, Entries)
{
    Volume v(32 << 20, false, 16);
    size_t a = v.entry("A       TXT"), b = v.entry("B       TXT"), h = v.entry("H       SYS");

    v.image.bytes[a + 1] = '*';
    v.image.bytes[a + 9] = 'x';
    std::memcpy(&v.image.bytes[b], "H       SYS", 11);
    v.put16(h + 24, v.word(h + 24) | 0x1E0);
    v.image.bytes[h + 11] |= 0x40;
    expect_repaired(v);

    EXPECT_NE(v.entry("A_      TXT"), 0u);
    EXPECT_NE(v.entry("H~1     SYS"), 0u);
}

TEST(FsRepair, DotsAndLongNames)
{
    Volume v(32 << 20, false, 16);

    v.add_file("A long file name.txt", 10);

    size_t sub    = v.entry("SUB        ");
    size_t dotdot = (size_t)(v.word(14) + v.image.bytes[16] * v.word(22)) * 512 + v.word(17) * 32 +
                    (v.word(sub + 26) - 2) * (size_t)v.image.bytes[13] * 512 + 32;
    size_t piece  = 0;

    for(size_t at = v.root(); at < v.root() + v.word(17) * 32 && !piece; at += 32)
        if(v.image.bytes[at + 11] == 0x0F && (v.image.bytes[at] & 0x40)) piece = at;

    v.put16(dotdot + 26, v.word(sub + 26));
    v.image.bytes[piece + 13] ^= 0x01;
    expect_repaired(v);
    EXPECT_EQ(v.word(dotdot + 26), 0u);
}

TEST(FsRepair, Fat32BootAndFsinfo)
{
    Volume v(300 << 20, false, 32);
    size_t fsinfo = v.word(48) * 512, backup = v.word(50) * 512;

    v.put16(fsinfo + 488, 12345);
    v.image.bytes[backup + 3] ^= 0x20;
    expect_repaired(v);
}

TEST(FsRepair, SavedSectorsUndoTheRepairs)
{
    Volume v(32 << 20, false, 16);
    size_t a = v.entry("A       TXT"), b = v.entry("B       TXT");

    v.set_fat16(3000, 0xFFFF);
    v.put16(b + 26, v.word(a + 26));
    v.image.bytes[a + 1] = '*';

    std::vector<uint8_t> damaged = v.image.bytes;

    ASSERT_EQ(v.repair(), FS_OK);
    EXPECT_NE(v.image.bytes, damaged);
    EXPECT_FALSE(v.saved.empty());

    // Each sector written back as it was gives the damaged volume again.
    for(const auto &[sector, data] : v.saved) std::memcpy(&v.image.bytes[sector * 512], data.data(), data.size());

    EXPECT_EQ(v.image.bytes, damaged);
}

TEST(FsRepair, ReadOnlyOrNotAskedChangesNothing)
{
    Volume v(32 << 20, false, 16);

    v.set_fat16(3000, 0xFFFF);

    std::vector<uint8_t> before = v.image.bytes;

    ASSERT_EQ(v.repair(FS_FIX_SKIP), FS_OK);
    EXPECT_EQ(v.report.fixed, 0u);
    EXPECT_EQ(v.image.bytes, before);
    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_EQ(v.image.bytes, before);
}

namespace
{

void expect_exfat_repaired(Volume &v)
{
    ASSERT_EQ(v.repair(), FS_OK);
    EXPECT_GT(v.report.fixed, 0u);
    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_EQ(v.report.errors, 0u) << (v.problems.empty() ? "" : v.problems[0]);
    EXPECT_TRUE(fsck_exfat_clean(v.image));
}

}  // namespace

TEST(FsRepair, ExfatBootRegion)
{
    Volume v(64 << 20, true);

    v.image.bytes[200] ^= 0xFF;
    expect_exfat_repaired(v);
}

TEST(FsRepair, ExfatEntrySets)
{
    Volume      v(64 << 20, true);
    ExfatLayout layout{v};
    size_t      file = layout.root_entry(0x85);

    // A changed name: its set's checksum and its hash are wrong; then more valid data than data.
    v.image.bytes[file + 64 + 2] ^= 0x01;
    v.image.bytes[file + 32 + 8] = 0xFF;
    v.image.bytes[file + 32 + 9] = 0xFF;
    expect_exfat_repaired(v);
}

TEST(FsRepair, ExfatBitmap)
{
    Volume      v(64 << 20, true);
    ExfatLayout layout{v};
    size_t      bitmap = layout.root_entry(0x81), file = layout.root_entry(0x85);
    size_t      bits = layout.cluster(v.dword(bitmap + 20));
    uint32_t    last = v.dword(92) - 1, used = v.dword(file + 32 + 20) - 2;

    // A cluster marked in use that nothing holds, and a file's cluster marked free.
    v.image.bytes[bits + last / 8] |= (uint8_t)(1 << last % 8);
    v.image.bytes[bits + used / 8] &= (uint8_t)~(1 << used % 8);
    expect_exfat_repaired(v);
}

TEST(FsRepair, ExfatCrossLinked)
{
    Volume      v(64 << 20, true);
    ExfatLayout layout{v};
    size_t      first = layout.root_entry(0x85), second = 0;

    // The second file's set, after the first one's.
    for(size_t at = first + 32; at < first + 32 * 19 && !second; at += 32)
        if(v.image.bytes[at] == 0x85) second = at;

    ASSERT_NE(second, 0u);
    v.put16(second + 32 + 20, v.word(first + 32 + 20));
    v.put16(second + 32 + 22, v.word(first + 32 + 22));

    // The checksum follows the change, as a damaged volume's might.
    std::vector<uint8_t> set(&v.image.bytes[second], &v.image.bytes[second] + 32 * (v.image.bytes[second + 1] + 1));
    uint16_t             sum = 0;

    for(size_t i = 0; i < set.size(); i++)
        if(i != 2 && i != 3) sum = (uint16_t)(((sum & 1) ? 0x8000 : 0) + (sum >> 1) + set[i]);

    v.put16(second + 2, sum);
    expect_exfat_repaired(v);
}

namespace
{

/** The data of the root directory's short name file, .dos64-shortnames (D016), and the size it has. */
size_t names_file(Volume &v, ExfatLayout &layout, size_t *size_at = nullptr)
{
    size_t root = layout.cluster(v.dword(96));

    for(size_t at = root; at < root + layout.cluster_size(); at += 32)
    {
        if(v.image.bytes[at] != 0x85 || v.image.bytes[at + 64] != 0xC1) continue;

        std::string name;

        for(int i = 0; i < v.image.bytes[at + 32 + 3]; i++)
            name += (char)v.image.bytes[at + 64 + i / 15 * 32 + 2 + i % 15 * 2];

        if(name != ".dos64-shortnames") continue;

        if(size_at) *size_at = at + 32 + 24;

        return layout.cluster(v.dword(at + 32 + 20));
    }

    return 0;
}

/** The records of a short name file: each short name, by the long name it is for. */
std::map<std::string, std::string> names_records(const Volume &v, size_t data)
{
    std::map<std::string, std::string> records;
    size_t                             at = data + 16;

    for(uint32_t r = 0; r < v.dword(data + 12); r++)
    {
        std::string long_name;

        for(int i = 0; i < v.image.bytes[at + 11]; i++) long_name += (char)v.image.bytes[at + 12 + i * 2];

        records[long_name] = std::string(reinterpret_cast<const char *>(&v.image.bytes[at]), 11);
        at += 12 + 2 * (size_t)v.image.bytes[at + 11];
    }

    return records;
}

/** The offset of the record for @p long_name. */
size_t names_record(const Volume &v, size_t data, const char *long_name)
{
    size_t at = data + 16;

    for(uint32_t r = 0; r < v.dword(data + 12); r++)
    {
        std::string name;

        for(int i = 0; i < v.image.bytes[at + 11]; i++) name += (char)v.image.bytes[at + 12 + i * 2];

        if(name == long_name) return at;

        at += 12 + 2 * (size_t)v.image.bytes[at + 11];
    }

    return 0;
}

}  // namespace

TEST(FsCheck, ExfatShortNameFileInStep)
{
    Volume      v(64 << 20, true);
    ExfatLayout layout{v};

    v.add_file("A long file name.txt", 10);

    size_t data = names_file(v, layout);

    ASSERT_NE(data, 0u);

    auto records = names_records(v, data);

    EXPECT_EQ(records.size(), 5u);
    EXPECT_EQ(records["A.TXT"], "A       TXT");
    EXPECT_EQ(records["A long file name.txt"], "ALONGF~1TXT");

    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_EQ(v.report.errors, 0u) << (v.problems.empty() ? "" : v.problems[0]);
}

TEST(FsRepair, ExfatShortNameFileRecords)
{
    Volume      v(64 << 20, true);
    ExfatLayout layout{v};

    v.add_file("A long file name.txt", 10);

    size_t data = names_file(v, layout);

    ASSERT_NE(data, 0u);

    // A record for an entry that is gone, which leaves A.TXT without one; B.TXT given A.TXT's short name.
    size_t a = names_record(v, data, "A.TXT"), b = names_record(v, data, "B.TXT");

    ASSERT_NE(a, 0u);
    ASSERT_NE(b, 0u);
    v.image.bytes[a + 12] = 'Z';
    std::memcpy(&v.image.bytes[b], "A       TXT", 11);

    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_TRUE(has_problem(v, "short name file"));
    expect_exfat_repaired(v);

    auto records = names_records(v, data);

    EXPECT_EQ(records.size(), 5u);
    EXPECT_EQ(records.count("Z.TXT"), 0u);
    EXPECT_EQ(records["A.TXT"], "A       TXT");
    EXPECT_EQ(records["B.TXT"], "B       TXT");
    EXPECT_EQ(records["A long file name.txt"], "ALONGF~1TXT");
}

TEST(FsRepair, ExfatShortNameFileDamaged)
{
    Volume      v(64 << 20, true);
    ExfatLayout layout{v};
    size_t      size_at = 0;
    size_t      data    = names_file(v, layout, &size_at);

    ASSERT_NE(data, 0u);

    // A broken header and a size past the records: the file is made again from the directory.
    v.image.bytes[data] = 'X';
    expect_exfat_repaired(v);
    EXPECT_EQ(names_records(v, data).size(), 4u);
    EXPECT_EQ(std::memcmp(&v.image.bytes[data], "DOS64SFN", 8), 0);
}

TEST(FsRepair, UnreadableClustersMovedAndMarkedBad)
{
    Volume v(16 << 20, false, 16);
    size_t a       = v.entry("A       TXT");
    size_t cluster = (size_t)v.image.bytes[13] * 512;
    size_t data    = v.root() + v.word(17) * 32;

    ASSERT_NE(a, 0u);

    uint32_t first = v.word(a + 26), second = v.word(v.fat(0) + first * 2), free_cluster = 1000;

    ASSERT_GE(second, 2u);
    ASSERT_LT(second, 0xFFF8u);
    ASSERT_EQ(v.word(v.fat(0) + free_cluster * 2), 0u);

    // Both of A.TXT's clusters, and a free one.
    v.set_unreadable(first);
    v.set_unreadable(second);
    v.set_unreadable(free_cluster);

    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_TRUE(has_problem(v, "could not read"));
    EXPECT_EQ(v.report.unreadable, 3u);

    ASSERT_EQ(v.repair(), FS_OK);
    EXPECT_EQ(v.report.marked_bad, 3u);
    EXPECT_EQ(v.report.unreadable, 0u);

    for(uint32_t n : {first, second, free_cluster}) EXPECT_EQ(v.word(v.fat(0) + n * 2), 0xFFF7u) << n;

    // A.TXT is in new clusters, with what it held.
    uint32_t held = 0;

    for(uint32_t n = v.word(a + 26); n >= 2 && n < 0xFFF8; n = v.word(v.fat(0) + n * 2), held++)
    {
        EXPECT_NE(n, first);
        EXPECT_NE(n, second);
        EXPECT_EQ(v.image.bytes[data + (n - 2) * cluster], 'x');
    }

    EXPECT_EQ(held, (5000 + cluster - 1) / cluster);

    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_EQ(v.report.errors, 0u) << (v.problems.empty() ? "" : v.problems[0]);
    EXPECT_EQ(v.report.bad_clusters, 3u);
    EXPECT_EQ(v.report.unreadable, 0u);
    EXPECT_TRUE(fsck_fat_clean(v.image));
}

TEST(FsRepair, ExfatUnreadableClustersMovedAndMarkedBad)
{
    Volume      v(64 << 20, true);
    ExfatLayout layout{v};
    size_t      file   = layout.root_entry(0x85);
    size_t      stream = file + 32;
    uint32_t    first  = v.dword(stream + 20);
    uint32_t    count  = (uint32_t)((v.dword(stream + 24) + layout.cluster_size() - 1) / layout.cluster_size());

    ASSERT_GE(count, 2u);

    // A file kept without a FAT chain, its last cluster unreadable, and a free cluster.
    ASSERT_TRUE(v.image.bytes[stream + 1] & 2);

    uint32_t last = first + count - 1, free_cluster = v.dword(92) - 1;

    v.set_unreadable(last);
    v.set_unreadable(free_cluster);
    expect_exfat_repaired(v);
    EXPECT_EQ(v.report.bad_clusters, 2u);

    // The file has a FAT chain now, to a new cluster in place of the bad one.
    size_t fat = v.dword(80) * 512ull;

    EXPECT_FALSE(v.image.bytes[stream + 1] & 2);
    EXPECT_EQ(v.dword(fat + last * 4), 0xFFFFFFF7u);
    EXPECT_EQ(v.dword(fat + free_cluster * 4), 0xFFFFFFF7u);
    EXPECT_NE(v.dword(fat + (last - 1) * 4), last);
    EXPECT_EQ(v.image.bytes[layout.cluster(v.dword(fat + (last - 1) * 4))], 'x');
}

TEST(FsRepair, UnreadableDirectoryClusterMoved)
{
    Volume v(16 << 20, false, 16);
    size_t sub = v.entry("SUB        ");

    ASSERT_NE(sub, 0u);

    uint32_t first = v.word(sub + 26);

    v.set_unreadable(first);
    ASSERT_EQ(v.repair(), FS_OK);
    EXPECT_NE(v.word(sub + 26), first);
    ASSERT_EQ(v.check(), FS_OK);
    EXPECT_EQ(v.report.errors, 0u) << (v.problems.empty() ? "" : v.problems[0]);
    EXPECT_EQ(v.report.bad_clusters, 1u);
    EXPECT_TRUE(fsck_fat_clean(v.image));
}

TEST(FsCheck, NotAFilesystem)
{
    Image           image;
    fs_check_report report;

    image.bytes.assign(1 << 20, 0);

    fs_device device = image.device(true);

    EXPECT_EQ(fs_check(&device, &report, nullptr), FS_NOT_FS);
}