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
 * @file windows_tests.cpp
 * @brief Unit tests for the NTFS reader, reading a volume that Windows 11 formatted and filled.
 *
 * images/windows.img.xz is the volume make-windows-image.ps1 made on Windows 11 25H2: Windows' short names (turned
 * on for it), a folder NTFS compresses, compact files, a sparse file, a named stream, a hard link, and symbolic links
 * and a junction, relative, absolute, broken and looping. Its text files are the lines text() makes.
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "ntfsread.h"

namespace
{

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

std::vector<uint8_t> image;

int read_image(void *, uint64_t sector, uint32_t count, void *buffer)
{
    uint64_t offset = sector * 512, length = (uint64_t)count * 512;
    if(offset + length > image.size()) return 1;
    std::memcpy(buffer, &image[offset], length);
    return 0;
}

/* The lines make-windows-image.ps1 writes: "<seed> line <n, six digits> of a file Windows wrote.", CR LF. */
std::string text(const std::string &seed, int lines)
{
    std::string out;
    char        line[128];
    for(int i = 0; i < lines; i++)
    {
        std::snprintf(line, sizeof(line), "%s line %06d of a file Windows wrote.\r\n", seed.c_str(), i);
        out += line;
    }
    return out;
}

/* NTFS time of 2023-07-15 11:45:30 UTC, README.TXT's. */
constexpr uint64_t readme_time = (1689421530ull + 11644473600ull) * 10000000ull;

class WindowsVolume : public ::testing::Test
{
protected:
    ntfs_rd_volume *volume = nullptr;
    long            baseline;

    void SetUp() override
    {
        baseline = live_blocks;
        ASSERT_EQ(ntfs_rd_init(&host), 0);
        if(image.empty())
        {
            std::ifstream file(DOS64_NTFS_WINDOWS_IMAGE, std::ios::binary | std::ios::ate);
            ASSERT_TRUE(file) << "cannot read " << DOS64_NTFS_WINDOWS_IMAGE;
            image.resize((size_t)file.tellg());
            file.seekg(0);
            file.read((char *)image.data(), (std::streamsize)image.size());
        }
        ntfs_rd_device dev = {read_image, nullptr, 512, image.size() / 512};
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

    /* Reads a whole file, with what describes it in @p info. */
    std::string read(const std::string &path, ntfs_rd_info *info = nullptr)
    {
        ntfs_rd_file *file = nullptr;
        int           err  = ntfs_rd_open(volume, path.c_str(), &file);
        EXPECT_EQ(err, 0) << path;
        if(err) return "";
        ntfs_rd_info i;
        EXPECT_EQ(ntfs_rd_stat(file, &i), 0);
        std::string data(i.size, '\0');
        size_t      done = 0;
        EXPECT_EQ(ntfs_rd_read(file, 0, data.data(), data.size(), &done), 0) << path;
        EXPECT_EQ(done, data.size()) << path;
        ntfs_rd_close(file);
        if(info) *info = i;
        return data;
    }

    /* Lists a directory: each entry's description, and its short name in @p short_names. */
    std::map<std::string, ntfs_rd_info> list(const std::string                  &path,
                                             std::map<std::string, std::string> *short_names = nullptr)
    {
        std::map<std::string, ntfs_rd_info> entries;

        struct Context
        {
            std::map<std::string, ntfs_rd_info> *entries;
            std::map<std::string, std::string>  *short_names;
        } context = {&entries, short_names};

        ntfs_rd_file *dir = nullptr;
        EXPECT_EQ(ntfs_rd_open(volume, path.c_str(), &dir), 0) << path;
        if(!dir) return entries;
        int err = ntfs_rd_list(
            dir,
            [](void *c, const ntfs_rd_dirent *e)
            {
                auto       *ctx = static_cast<Context *>(c);
                std::string name(e->name, e->name_len);
                (*ctx->entries)[name] = e->info;
                if(ctx->short_names) (*ctx->short_names)[name] = e->short_name;
                return 0;
            },
            &context);
        EXPECT_EQ(err, 0);
        ntfs_rd_close(dir);
        return entries;
    }
};

TEST_F(WindowsVolume, DescribesTheVolume)
{
    struct ntfs_rd_volume_info info;
    ASSERT_EQ(ntfs_rd_volume_info(volume, &info), 0);
    EXPECT_STREQ(info.label, "WINSMALL");
    EXPECT_EQ(info.cluster_size, 4096u);
    EXPECT_EQ(info.major_version, 3);
    EXPECT_EQ(info.minor_version, 1);
    EXPECT_GT(info.free_clusters, 0u);
    EXPECT_LT(info.free_clusters, info.clusters);
}

TEST_F(WindowsVolume, ReadsEveryFile)
{
    const struct
    {
        const char *path, *seed;
        int         lines;
    } files[] = {
        {                                                          "README.TXT", "readme",   40},
        {                                            "Letter to the editor.txt", "letter",    5},
        {"\xce\x95\xce\xbb\xce\xbb\xce\xb7\xce\xbd\xce\xb9\xce\xba\xce\xac.txt",  "greek",    3},
        {                                                          "Hidden.txt", "hidden",    2},
        {                   "Deep\\Level one\\Level two\\Level three\\leaf.txt",   "leaf",    4},
        {                                                "Compressed\\text.txt",  "ctext", 3000},
        {                                                        "WOF\\lzx.txt", "woflzx", 3000},
        {                                                   "WOF\\xpress4k.txt",  "wofx4", 3000},
        {                                                "Streams\\streams.txt",   "main",    4},
        {                                                   "Links\\target.txt", "target",    7},
        {                                                "Links\\hard link.txt", "target",    7},
    };

    for(const auto &f : files) EXPECT_TRUE(read(f.path) == text(f.seed, f.lines)) << f.path;
    for(int i = 1; i <= 6; i++)
    {
        std::string path = "Similar\\Long File Name " + std::to_string(i) + ".txt";
        EXPECT_TRUE(read(path) == text("similar" + std::to_string(i), 2)) << path;
    }

    ntfs_rd_info info;
    std::string  holes = read("Sparse\\holes.bin", &info);
    ASSERT_EQ(holes.size(), 1048576u);
    std::string expected(1048576, '\0');
    std::string first = text("sparse0", 10), second = text("sparse524288", 10);
    expected.replace(0, first.size(), first);
    expected.replace(524288, second.size(), second);
    EXPECT_TRUE(holes == expected);
    EXPECT_TRUE(info.attributes & NTFS_RD_ATTR_SPARSE);
    EXPECT_LT(info.allocated, info.size);
}

TEST_F(WindowsVolume, GivesWindowsShortNames)
{
    std::map<std::string, std::string> short_names;
    auto                               root = list("", &short_names);
    EXPECT_EQ(short_names["Letter to the editor.txt"], "LETTER~1.TXT");
    EXPECT_EQ(short_names["Compressed"], "COMPRE~1");
    EXPECT_EQ(short_names["\xce\x95\xce\xbb\xce\xbb\xce\xb7\xce\xbd\xce\xb9\xce\xba\xce\xac.txt"], "08DE~1.TXT");
    EXPECT_EQ(short_names["README.TXT"], "");
    EXPECT_EQ(short_names["Hidden.txt"], "");
    EXPECT_TRUE(root["Hidden.txt"].attributes & NTFS_RD_ATTR_HIDDEN);
    EXPECT_EQ(root["README.TXT"].last_write, readme_time);

    short_names.clear();
    list("Similar", &short_names);
    EXPECT_EQ(short_names["Long File Name 1.txt"], "LONGFI~1.TXT");
    EXPECT_EQ(short_names["Long File Name 4.txt"], "LONGFI~4.TXT");
    EXPECT_EQ(short_names["Long File Name 5.txt"], "LO8FE5~1.TXT");
    EXPECT_EQ(short_names["Long File Name 6.txt"], "LO3AB1~1.TXT");

    /* Windows' short names find their files. */
    EXPECT_TRUE(read("SIMILAR\\LO3AB1~1.TXT") == text("similar6", 2));
    EXPECT_TRUE(read("COMPRE~1\\TEXT.TXT") == text("ctext", 3000));
}

TEST_F(WindowsVolume, TellsCompressedAndCompactFiles)
{
    ntfs_rd_info info;
    read("Compressed\\text.txt", &info);
    EXPECT_TRUE(info.attributes & NTFS_RD_ATTR_COMPRESSED);
    EXPECT_LT(info.allocated, info.size);
    read("WOF\\lzx.txt", &info);
    EXPECT_EQ(info.attributes & (NTFS_RD_ATTR_REPARSE | NTFS_RD_ATTR_SPARSE), 0u);
    EXPECT_EQ(info.size, 135000u);
}

TEST_F(WindowsVolume, FollowsSymbolicLinksAndJunctions)
{
    ntfs_rd_info link, target;
    /* A relative link to a file, and an absolute one, "C:\README.TXT", which names the volume's root. */
    EXPECT_TRUE(read("Links\\relative.txt", &link) == text("target", 7));
    read("Links\\target.txt", &target);
    EXPECT_EQ(link.mft_record, target.mft_record);
    EXPECT_TRUE(read("Links\\absolute.txt") == text("readme", 40));
    /* A relative link to a directory, "..\Similar", and a junction, "\??\C:\Deep", walked through. */
    EXPECT_TRUE(read("Links\\up dir\\Long File Name 2.txt") == text("similar2", 2));
    EXPECT_TRUE(read("links\\ROOT JUNCTION\\Level one\\Level two\\Level three\\leaf.txt") == text("leaf", 4));
    EXPECT_EQ(list("Links\\up dir").size(), 6u);

    std::map<std::string, std::string> short_names;
    auto                               entries = list("Links", &short_names);
    EXPECT_EQ(entries.size(), 6u);
    ASSERT_TRUE(entries.count("up dir"));
    EXPECT_TRUE(entries["up dir"].attributes & NTFS_RD_ATTR_DIRECTORY);
    EXPECT_EQ(short_names["up dir"], "UPDIR~1");
    ASSERT_TRUE(entries.count("root junction"));
    EXPECT_TRUE(entries["root junction"].attributes & NTFS_RD_ATTR_DIRECTORY);
    ASSERT_TRUE(entries.count("relative.txt"));
    EXPECT_EQ(entries["relative.txt"].size, text("target", 7).size());
    EXPECT_EQ(entries["relative.txt"].mft_record, target.mft_record);
    EXPECT_EQ(entries["absolute.txt"].size, 1800u);
    /* A link to nothing and a link to itself are left out, and cannot be opened. */
    EXPECT_FALSE(entries.count("broken.txt"));
    EXPECT_FALSE(entries.count("loop"));
    for(const char *path : {"Links\\broken.txt", "Links\\loop", "Links\\loop\\x"})
    {
        ntfs_rd_file *file = nullptr;
        EXPECT_EQ(ntfs_rd_open(volume, path, &file), NTFS_RD_ENOENT) << path;
    }
}

}  // namespace