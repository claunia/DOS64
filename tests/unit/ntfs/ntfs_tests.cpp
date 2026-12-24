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
 * @file ntfs_tests.cpp
 * @brief Unit tests for the NTFS reader, reading a volume that ntfs-3g and wimlib wrote.
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "content.h"
#include "ntfsread.h"

namespace
{

/* Every allocation of the reader, counted so that the tests see what it leaks. */
long live_blocks;

void *test_alloc(size_t size)
{
    live_blocks++;
    return std::malloc(size);
}

void test_free(void *p)
{
    if(p) live_blocks--;
    std::free(p);
}

std::vector<std::string> messages;

void test_log(const char *message) { messages.emplace_back(message); }

const ntfs_rd_host host = {test_alloc, test_free, test_log};

/* The image, read through a sector reader that can be made to fail. */
struct Disk
{
    std::vector<uint8_t> bytes;
    uint32_t             sector_size = 512;
    bool                 failing     = false;
    long                 reads       = 0;

    static int read(void *context, uint64_t sector, uint32_t count, void *buffer)
    {
        auto    *self   = static_cast<Disk *>(context);
        uint64_t offset = sector * self->sector_size, length = (uint64_t)count * self->sector_size;
        if(self->failing || offset + length > self->bytes.size()) return 1;
        std::memcpy(buffer, &self->bytes[offset], length);
        self->reads++;
        return 0;
    }

    ntfs_rd_device device() { return {read, this, sector_size, bytes.size() / sector_size}; }
};

bool load(Disk &disk)
{
    std::ifstream file(DOS64_NTFS_IMAGE, std::ios::binary | std::ios::ate);
    if(!file) return false;
    disk.bytes.resize((size_t)file.tellg());
    file.seekg(0);
    file.read((char *)disk.bytes.data(), (std::streamsize)disk.bytes.size());
    return (bool)file;
}

std::vector<uint8_t> expected(const ntfs_test_file &f, uint32_t seed)
{
    std::vector<uint8_t> data(f.size);
    ntfs_test_fill(f.kind, seed, 0, data.data(), data.size());
    return data;
}

class NtfsRead : public ::testing::Test
{
protected:
    Disk            disk;
    ntfs_rd_volume *volume = nullptr;
    long            baseline;

    void SetUp() override
    {
        baseline = live_blocks;
        ASSERT_EQ(ntfs_rd_init(&host), 0);
        ASSERT_TRUE(load(disk)) << "cannot read " << DOS64_NTFS_IMAGE;
        ntfs_rd_device dev = disk.device();
        ASSERT_EQ(ntfs_rd_mount(&dev, &volume), 0);
    }

    void TearDown() override
    {
        if(volume) ntfs_rd_unmount(volume);
        ntfs_rd_exit();
        EXPECT_EQ(live_blocks, baseline) << "the reader leaked memory";
        for(const std::string &m : messages) ADD_FAILURE() << "the driver said: " << m;
        messages.clear();
    }

    /* Opens a file, failing the test when it cannot. */
    ntfs_rd_file *open(const std::string &path)
    {
        ntfs_rd_file *file = nullptr;
        int           err  = ntfs_rd_open(volume, path.c_str(), &file);
        EXPECT_EQ(err, 0) << path;
        return err ? nullptr : file;
    }

    std::vector<uint8_t> read_all(ntfs_rd_file *file)
    {
        ntfs_rd_info info;
        EXPECT_EQ(ntfs_rd_stat(file, &info), 0);
        std::vector<uint8_t> data(info.size);
        size_t               done = 0;
        EXPECT_EQ(ntfs_rd_read(file, 0, data.data(), data.size(), &done), 0);
        EXPECT_EQ(done, data.size());
        return data;
    }

    std::map<std::string, ntfs_rd_info> list(const std::string &path, std::vector<std::string> *order = nullptr,
                                             std::map<std::string, std::string> *short_names = nullptr)
    {
        std::map<std::string, ntfs_rd_info> entries;

        struct Context
        {
            std::map<std::string, ntfs_rd_info> *entries;
            std::vector<std::string>            *order;
            std::map<std::string, std::string>  *short_names;
        } context = {&entries, order, short_names};

        ntfs_rd_file *dir = open(path);
        if(!dir) return entries;
        int err = ntfs_rd_list(
            dir,
            [](void *c, const ntfs_rd_dirent *e)
            {
                auto       *ctx = static_cast<Context *>(c);
                std::string name(e->name, e->name_len);
                EXPECT_EQ(std::strlen(e->name), e->name_len);
                EXPECT_EQ(std::strlen(e->short_name), e->short_name_len);
                (*ctx->entries)[name] = e->info;
                if(ctx->short_names) (*ctx->short_names)[name] = e->short_name;
                if(ctx->order) ctx->order->push_back(name);
                return 0;
            },
            &context);
        EXPECT_EQ(err, 0);
        ntfs_rd_close(dir);
        return entries;
    }
};

TEST_F(NtfsRead, DescribesTheVolume)
{
    char     label[8];
    uint64_t serial = 0;
    ntfs_rd_volume_label(volume, label, sizeof(label), &serial);
    EXPECT_STREQ(label, "DOS64NT");

    struct ntfs_rd_volume_info info;
    ASSERT_EQ(ntfs_rd_volume_info(volume, &info), 0);
    EXPECT_EQ(info.serial, serial);
    EXPECT_STREQ(info.label, NTFS_TEST_LABEL);
    EXPECT_EQ(info.cluster_size, 4096u);
    EXPECT_EQ(info.major_version, 3);
    EXPECT_EQ(info.minor_version, 1);
    EXPECT_GE(info.clusters, 4095u);
    EXPECT_LE(info.clusters, 4096u);
    EXPECT_GT(info.free_clusters, 0u);
    EXPECT_LT(info.free_clusters, info.clusters);
    EXPECT_NE(info.serial, 0u);
}

TEST_F(NtfsRead, ReadsEveryFile)
{
    for(size_t i = 0; i < sizeof(ntfs_test_files) / sizeof(ntfs_test_files[0]); i++)
    {
        const ntfs_test_file &f    = ntfs_test_files[i];
        ntfs_rd_file         *file = open(f.path);
        ASSERT_NE(file, nullptr);
        ntfs_rd_info info;
        ASSERT_EQ(ntfs_rd_stat(file, &info), 0);
        EXPECT_EQ(info.size, f.size) << f.path;
        EXPECT_EQ(info.attributes & NTFS_RD_ATTR_DIRECTORY, 0u) << f.path;
        EXPECT_TRUE(read_all(file) == expected(f, (uint32_t)i)) << f.path;
        ntfs_rd_close(file);
    }
}

TEST_F(NtfsRead, ReadsPiecesAcrossPagesAndUnits)
{
    /* Odd offsets and lengths, across pages, compression units and WOF chunks. */
    const char *paths[] = {"big.bin",
                           "sparse.bin",
                           "frag2.bin",
                           "compressed/text.txt",
                           "compressed/sparse.bin",
                           "compressed/random.bin",
                           "wof/lzx.txt",
                           "wof/xpress16k.txt",
                           "wof/mixed.bin"};
    for(const char *path : paths)
    {
        size_t i = 0;
        while(std::strcmp(ntfs_test_files[i].path, path) != 0) i++;
        std::vector<uint8_t> want = expected(ntfs_test_files[i], (uint32_t)i);
        ntfs_rd_file        *file = open(path);
        ASSERT_NE(file, nullptr);
        for(uint64_t offset = 1; offset < want.size(); offset += 12345)
        {
            uint8_t buffer[9000];
            size_t  done = 0;
            ASSERT_EQ(ntfs_rd_read(file, offset, buffer, sizeof(buffer), &done), 0) << path << " at " << offset;
            size_t length = std::min(sizeof(buffer), (size_t)(want.size() - offset));
            ASSERT_EQ(done, length) << path << " at " << offset;
            ASSERT_EQ(std::memcmp(buffer, &want[offset], length), 0) << path << " at " << offset;
        }
        uint8_t byte;
        size_t  done = 1;
        EXPECT_EQ(ntfs_rd_read(file, want.size(), &byte, 1, &done), 0);
        EXPECT_EQ(done, 0u);
        EXPECT_EQ(ntfs_rd_read(file, want.size() + 100000, &byte, 1, &done), 0);
        EXPECT_EQ(done, 0u);
        ntfs_rd_close(file);
    }
}

TEST_F(NtfsRead, ListsTheRootWithLongNames)
{
    std::map<std::string, std::string> short_names;
    auto                               entries = list("", nullptr, &short_names);
    EXPECT_TRUE(entries.count("A file with a rather long name, spaces and more.text"));
    EXPECT_TRUE(entries.count("\xc3\x9c"
                              "n\xc3\xaf"
                              "c\xc3\xb6"
                              "d\xc3\xa9 \xe6\x97\xa5\xe6\x9c\xac.txt"));
    EXPECT_TRUE(entries.count("MixedCase.Txt"));
    EXPECT_TRUE(entries.count("README.TXT"));
    /* Neither the short name of a long name, which comes with the long name, nor NTFS's own files, nor the dot
     * entries. */
    EXPECT_FALSE(entries.count("AFILEW~1.TEX"));
    EXPECT_EQ(short_names["A file with a rather long name, spaces and more.text"], "AFILEW~1.TEX");
    EXPECT_EQ(short_names["README.TXT"], "");
    EXPECT_EQ(short_names["MixedCase.Txt"], "");
    EXPECT_FALSE(entries.count("$MFT"));
    EXPECT_FALSE(entries.count("."));
    EXPECT_FALSE(entries.count(".."));
    ASSERT_TRUE(entries.count("compressed"));
    EXPECT_TRUE(entries["compressed"].attributes & NTFS_RD_ATTR_DIRECTORY);
    EXPECT_EQ(entries["compressed"].size, 0u);
    ASSERT_TRUE(entries.count("big.bin"));
    EXPECT_EQ(entries["big.bin"].size, 1048576u + 1234u);
    EXPECT_EQ(entries["big.bin"].attributes & NTFS_RD_ATTR_DIRECTORY, 0u);
}

TEST_F(NtfsRead, ListsADirectoryOfManyEntriesInOrder)
{
    std::vector<std::string> order;
    auto                     entries = list("\\MANY", &order);
    ASSERT_EQ(entries.size(), (size_t)NTFS_TEST_MANY);
    for(unsigned i = 0; i < NTFS_TEST_MANY; i++)
    {
        char name[32];
        ntfs_test_many_name(i, name, sizeof(name));
        ASSERT_EQ(order[i], name);
        EXPECT_EQ(entries[name].size, 50u + i % 100);
    }

    char name[32], path[64];
    ntfs_test_many_name(437, name, sizeof(name));
    std::snprintf(path, sizeof(path), "many/%s", name);
    ntfs_rd_file *file = open(path);
    ASSERT_NE(file, nullptr);
    ntfs_test_file f = {path, NTFS_TEST_TEXT, 50 + 437 % 100, 0};
    EXPECT_TRUE(read_all(file) == expected(f, 1000 + 437));
    ntfs_rd_close(file);
}

TEST_F(NtfsRead, StopsListingWhenAsked)
{
    ntfs_rd_file *dir = open("MANY");
    ASSERT_NE(dir, nullptr);
    int seen = 0;
    int err  = ntfs_rd_list(
        dir,
        [](void *c, const ntfs_rd_dirent *)
        {
            int *n = static_cast<int *>(c);
            return ++*n == 10 ? 42 : 0;
        },
        &seen);
    EXPECT_EQ(err, 42);
    EXPECT_EQ(seen, 10);
    ntfs_rd_close(dir);
}

TEST_F(NtfsRead, FindsNamesWithoutCaseAndByShortName)
{
    ntfs_rd_info a, b, c;
    for(const char *path : {"mixedcase.txt", "MIXEDCASE.TXT", "/MixedCase.Txt"})
    {
        ntfs_rd_file *file = open(path);
        ASSERT_NE(file, nullptr);
        ASSERT_EQ(ntfs_rd_stat(file, &a), 0);
        EXPECT_EQ(a.size, 777u);
        EXPECT_EQ(a.attributes & (NTFS_RD_ATTR_HIDDEN | NTFS_RD_ATTR_SYSTEM),
                  NTFS_RD_ATTR_HIDDEN | NTFS_RD_ATTR_SYSTEM);
        ntfs_rd_close(file);
    }

    ntfs_rd_file *longname  = open("A FILE WITH A RATHER LONG NAME, SPACES AND MORE.TEXT");
    ntfs_rd_file *shortname = open("afilew~1.tex");
    ASSERT_NE(longname, nullptr);
    ASSERT_NE(shortname, nullptr);
    ASSERT_EQ(ntfs_rd_stat(longname, &b), 0);
    ASSERT_EQ(ntfs_rd_stat(shortname, &c), 0);
    EXPECT_EQ(b.mft_record, c.mft_record);
    EXPECT_EQ(c.size, 5000u);
    ntfs_rd_close(longname);
    ntfs_rd_close(shortname);

    ntfs_rd_file *unicode = open("\xc3\xbc"
                                 "N\xc3\x8f"
                                 "C\xc3\x96"
                                 "D\xc3\x89 \xe6\x97\xa5\xe6\x9c\xac.TXT");
    ASSERT_NE(unicode, nullptr);
    ntfs_rd_close(unicode);
}

TEST_F(NtfsRead, OpensDeepPaths)
{
    ntfs_rd_file *file = open("\\deep/ER\\and/./Deeper\\leaf.txt");
    ASSERT_NE(file, nullptr);
    ntfs_rd_info info;
    ASSERT_EQ(ntfs_rd_stat(file, &info), 0);
    EXPECT_EQ(info.size, 100u);
    ntfs_rd_close(file);

    ntfs_rd_file *dir = open("deep\\er\\");
    ASSERT_NE(dir, nullptr);
    ASSERT_EQ(ntfs_rd_stat(dir, &info), 0);
    EXPECT_TRUE(info.attributes & NTFS_RD_ATTR_DIRECTORY);
    ntfs_rd_close(dir);
}

TEST_F(NtfsRead, GivesTimesAndAttributes)
{
    ntfs_rd_file *file = open("README.TXT");
    ASSERT_NE(file, nullptr);
    ntfs_rd_info info;
    ASSERT_EQ(ntfs_rd_stat(file, &info), 0);
    EXPECT_EQ(info.creation, NTFS_TEST_TIME_CREATE);
    EXPECT_EQ(info.last_write, NTFS_TEST_TIME_WRITE);
    EXPECT_EQ(info.last_access, NTFS_TEST_TIME_WRITE);
    EXPECT_EQ(info.mft_change, NTFS_TEST_TIME_WRITE);
    EXPECT_EQ(info.attributes & (NTFS_RD_ATTR_READONLY | NTFS_RD_ATTR_ARCHIVE),
              NTFS_RD_ATTR_READONLY | NTFS_RD_ATTR_ARCHIVE);
    EXPECT_EQ(info.size, 300u);
    EXPECT_EQ(info.allocated, 0u) << "a resident file takes no clusters";
    ntfs_rd_close(file);
}

TEST_F(NtfsRead, TellsCompressedAndSparseFiles)
{
    std::map<std::string, ntfs_rd_info> files = list("compressed");
    ASSERT_TRUE(files.count("text.txt"));
    EXPECT_TRUE(files["text.txt"].attributes & NTFS_RD_ATTR_COMPRESSED);
    EXPECT_LT(files["text.txt"].allocated, files["text.txt"].size);

    ntfs_rd_file *file = open("sparse.bin");
    ASSERT_NE(file, nullptr);
    ntfs_rd_info info;
    ASSERT_EQ(ntfs_rd_stat(file, &info), 0);
    EXPECT_TRUE(info.attributes & NTFS_RD_ATTR_SPARSE);
    EXPECT_EQ(info.allocated, info.size / 2);
    ntfs_rd_close(file);
}

TEST_F(NtfsRead, ShowsCompactFilesAsPlainFiles)
{
    std::map<std::string, ntfs_rd_info> files = list("wof");
    ASSERT_EQ(files.size(), 6u);
    for(const auto &[name, info] : files)
    {
        EXPECT_EQ(info.attributes & (NTFS_RD_ATTR_REPARSE | NTFS_RD_ATTR_SPARSE | NTFS_RD_ATTR_DIRECTORY), 0u) << name;
        EXPECT_GT(info.size, 0u) << name;
    }
}

TEST_F(NtfsRead, ReadsOnlyTheUnnamedDataOfFilesWithStreams)
{
    for(const char *path : {"streams.txt", "attrlist.txt"})
    {
        size_t i = 0;
        while(std::strcmp(ntfs_test_files[i].path, path) != 0) i++;
        ntfs_rd_file *file = open(path);
        ASSERT_NE(file, nullptr);
        EXPECT_TRUE(read_all(file) == expected(ntfs_test_files[i], (uint32_t)i)) << path;
        ntfs_rd_close(file);
    }
}

TEST_F(NtfsRead, ReportsErrors)
{
    ntfs_rd_file *file = nullptr;
    EXPECT_EQ(ntfs_rd_open(volume, "nothing.txt", &file), NTFS_RD_ENOENT);
    EXPECT_EQ(ntfs_rd_open(volume, "deep\\nothing\\leaf.txt", &file), NTFS_RD_ENOENT);
    EXPECT_EQ(ntfs_rd_open(volume, "README.TXT\\inside", &file), NTFS_RD_ENOTDIR);
    EXPECT_EQ(ntfs_rd_open(volume, "deep\\..\\README.TXT", &file), NTFS_RD_EINVAL);
    EXPECT_EQ(ntfs_rd_open(volume, std::string(300, 'x').c_str(), &file), NTFS_RD_ENAMETOOLONG);

    ntfs_rd_file *dir = open("deep");
    ASSERT_NE(dir, nullptr);
    uint8_t buffer[16];
    size_t  done = 99;
    EXPECT_EQ(ntfs_rd_read(dir, 0, buffer, sizeof(buffer), &done), NTFS_RD_EISDIR);
    EXPECT_EQ(done, 0u);
    ntfs_rd_close(dir);

    ntfs_rd_file *readme = open("README.TXT");
    ASSERT_NE(readme, nullptr);
    EXPECT_EQ(ntfs_rd_list(readme, [](void *, const ntfs_rd_dirent *) { return 0; }, nullptr), NTFS_RD_ENOTDIR);
    ntfs_rd_close(readme);
}

TEST_F(NtfsRead, SurvivesAFailingDevice)
{
    ntfs_rd_file *file = open("compressed/text.txt");
    ASSERT_NE(file, nullptr);
    disk.failing = true;
    std::vector<uint8_t> buffer(200000);
    size_t               done = 0;
    EXPECT_LT(ntfs_rd_read(file, 0, buffer.data(), buffer.size(), &done), 0);
    ntfs_rd_file *other = nullptr;
    EXPECT_LT(ntfs_rd_open(volume, "MANY\\MANY0123.TXT", &other), 0);
    disk.failing = false;
    ntfs_rd_close(file);
    ASSERT_FALSE(messages.empty()) << "the driver tells of the errors";
    EXPECT_EQ(messages[0].find("%p"), std::string::npos) << messages[0];
    EXPECT_NE(messages[0].find("ntfs"), std::string::npos) << messages[0];
    messages.clear();
}

TEST(NtfsMount, RefusesWhatIsNotNtfs)
{
    long baseline = live_blocks;
    ASSERT_EQ(ntfs_rd_init(&host), 0);
    Disk disk;
    disk.bytes.assign(4 << 20, 0);
    ntfs_rd_device  dev    = disk.device();
    ntfs_rd_volume *volume = nullptr;
    EXPECT_EQ(ntfs_rd_mount(&dev, &volume), NTFS_RD_EINVAL);
    EXPECT_EQ(volume, nullptr);

    ASSERT_TRUE(load(disk));
    disk.bytes[3] ^= 0xff; /* "NTFS" in the boot sector */
    dev = disk.device();
    EXPECT_EQ(ntfs_rd_mount(&dev, &volume), NTFS_RD_EINVAL);
    ntfs_rd_exit();
    EXPECT_EQ(live_blocks, baseline);
}

TEST(NtfsMount, MountsTwoVolumesAtOnce)
{
    long baseline = live_blocks;
    ASSERT_EQ(ntfs_rd_init(&host), 0);
    Disk a, b;
    ASSERT_TRUE(load(a));
    ASSERT_TRUE(load(b));
    ntfs_rd_device  da = a.device(), db = b.device();
    ntfs_rd_volume *va = nullptr, *vb = nullptr;
    ASSERT_EQ(ntfs_rd_mount(&da, &va), 0);
    ASSERT_EQ(ntfs_rd_mount(&db, &vb), 0);
    ntfs_rd_file *fa = nullptr, *fb = nullptr;
    ASSERT_EQ(ntfs_rd_open(va, "wof/xpress4k.txt", &fa), 0);
    ASSERT_EQ(ntfs_rd_open(vb, "wof/xpress8k.txt", &fb), 0);
    uint8_t x[100], y[100];
    size_t  done;
    EXPECT_EQ(ntfs_rd_read(fa, 1000, x, sizeof(x), &done), 0);
    EXPECT_EQ(ntfs_rd_read(fb, 1000, y, sizeof(y), &done), 0);
    EXPECT_NE(std::memcmp(x, y, sizeof(x)), 0) << "two files of different seeds";
    ntfs_rd_close(fa);
    ntfs_rd_close(fb);
    ntfs_rd_unmount(va);
    ntfs_rd_unmount(vb);
    ntfs_rd_exit();
    EXPECT_EQ(live_blocks, baseline);
}

}  // namespace