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
 * @file udf_tests.cpp
 * @brief Tests of the UDF reader on images mkudffs made, of every medium and UDF revision it knows.
 */

#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>
#include <string>
#include <vector>

extern "C"
{
#include "udf.h"
}

namespace
{
/** An image held in memory, read in sectors of a chosen size. */
struct Disk
{
    std::vector<uint8_t> bytes;
    uint32_t             sector_size = 2048;
    /// Sectors that fail to read, as if damaged: those holding an extended file entry of one of these types.
    std::set<uint8_t>    fail_file_types;
    unsigned             failures = 0;

    bool load(const std::string &name)
    {
        std::ifstream in(std::string(DOS64_UDF_IMAGES) + "/" + name, std::ios::binary);
        if(!in) return false;
        in.seekg(0, std::ios::end);
        bytes.resize((size_t)in.tellg());
        in.seekg(0);
        in.read(reinterpret_cast<char *>(bytes.data()), (std::streamsize)bytes.size());
        return (bool)in;
    }

    static bool read(void *context, uint64_t sector, uint32_t count, void *buffer)
    {
        Disk    *disk  = static_cast<Disk *>(context);
        uint64_t start = sector * disk->sector_size;
        uint64_t size  = (uint64_t)count * disk->sector_size;

        if(start + size > disk->bytes.size()) return false;
        memcpy(buffer, disk->bytes.data() + start, size);

        if(!disk->fail_file_types.empty())
            for(uint64_t at = 0; at + 28 <= size; at += disk->sector_size)
            {
                const uint8_t *p = static_cast<uint8_t *>(buffer) + at;
                if((p[0] | p[1] << 8) == 266 && disk->fail_file_types.count(p[27]))
                {
                    disk->failures++;
                    return false;
                }
            }
        return true;
    }

    udfr_device device()
    {
        udfr_device d = {};
        d.sector_size = sector_size;
        d.sectors     = bytes.size() / sector_size;
        d.read        = read;
        d.context     = this;
        return d;
    }
};

std::vector<uint8_t> pattern(size_t length, unsigned seed)
{
    std::vector<uint8_t> data(length);
    for(size_t i = 0; i < length; i++) data[i] = (uint8_t)(i * seed + i / 251);
    return data;
}

std::vector<uint8_t> frag(unsigned n)
{
    std::vector<uint8_t> data(200000);
    for(size_t i = 0; i < data.size(); i++) data[i] = (uint8_t)((i * 13 + n) % 256);
    return data;
}

/** A volume of an image. */
struct Mounted
{
    Disk         disk;
    udfr_device  device{};
    udfr_volume *volume = nullptr;

    ~Mounted() { udfr_unmount(volume); }

    udfr_status mount(const std::string &name, uint32_t sector_size)
    {
        if(!disk.load(name)) return UDFR_INVALID;
        disk.sector_size = sector_size;
        device           = disk.device();
        return udfr_mount(&device, &volume);
    }

    std::vector<uint8_t> read_all(const char *path)
    {
        udfr_entry entry;
        udfr_file *file = nullptr;
        EXPECT_EQ(udfr_find(volume, path, &entry), UDFR_OK) << path;
        EXPECT_EQ(udfr_open(volume, &entry, &file), UDFR_OK) << path;
        if(!file) return {};

        std::vector<uint8_t> data(entry.size);
        size_t               done = 0;
        EXPECT_EQ(udfr_read(file, 0, data.data(), data.size(), &done), UDFR_OK);
        EXPECT_EQ(done, data.size());
        udfr_close(file);
        return data;
    }

    std::vector<std::string> list(const char *path)
    {
        udfr_entry               directory, entry;
        udfr_dir                *dir = nullptr;
        std::vector<std::string> names;

        EXPECT_EQ(udfr_find(volume, path, &directory), UDFR_OK);
        EXPECT_EQ(udfr_dir_open(volume, &directory, &dir), UDFR_OK);
        if(!dir) return names;
        udfr_status status;
        while((status = udfr_dir_read(dir, &entry)) == UDFR_OK) names.push_back(entry.name);
        EXPECT_EQ(status, UDFR_END);
        udfr_dir_close(dir);
        return names;
    }
};

/** An image, the sector size it is read with, and what it is. */
struct Case
{
    const char *image;
    uint32_t    sector_size;
    uint16_t    revision;
    uint32_t    block_size;
    bool        linux_written;  ///< Linux wrote it: FRAG1.BIN and FRAG2.BIN; else udfimage.py: the attributes.
};

const Case cases[] = {
    {  "hd-102.img",  512, 0x0102,  512,  true},
    {  "hd-150.img",  512, 0x0150,  512,  true},
    {  "hd-201.img",  512, 0x0201,  512,  true},
    {"hd4k-201.img",  512, 0x0201, 4096,  true},
    {"hd4k-201.img", 4096, 0x0201, 4096,  true},
    {  "cd-102.img", 2048, 0x0102, 2048,  true},
    {  "cd-102.img",  512, 0x0102, 2048,  true},
    { "dvd-150.img", 2048, 0x0150, 2048,  true},
    { "dvd-201.img", 2048, 0x0201, 2048,  true},
    {"cdrw-150.img", 2048, 0x0150, 2048,  true},
    {"cdrw-201.img", 2048, 0x0201, 2048,  true},
    { "cdr-150.img", 2048, 0x0150, 2048, false},
    { "cdr-201.img", 2048, 0x0201, 2048, false},
    { "cdr-250.img", 2048, 0x0250, 2048, false},
    {"dvdr-260.img", 2048, 0x0260, 2048, false},
    { "bdr-250.img", 2048, 0x0250, 2048, false},
    {"meta-250.img", 2048, 0x0250, 2048,  true},
    {"meta-260.img",  512, 0x0260, 4096,  true},
};

class UdfImage : public testing::TestWithParam<Case>
{
protected:
    Mounted m;

    void SetUp() override
    {
        const Case &c = GetParam();
        ASSERT_EQ(m.mount(c.image, c.sector_size), UDFR_OK) << c.image;
    }
};
}  // namespace

TEST_P(UdfImage, Volume)
{
    EXPECT_STREQ(udfr_label(m.volume), "DOS64UDF");
    EXPECT_EQ(udfr_revision(m.volume), GetParam().revision);
    EXPECT_EQ(udfr_block_size(m.volume), GetParam().block_size);
    // mkudffs's --uuid=0123456789abcdef: 01234567h exclusive-ored with 89ABCDEFh.
    EXPECT_EQ(udfr_serial(m.volume), 0x88888888u);
}

TEST_P(UdfImage, RootDirectory)
{
    std::vector<std::string> names = m.list("\\");
    std::set<std::string>    have(names.begin(), names.end());

    for(const char *name : {"README.TXT", "A long file name with spaces, for the UDF reader of DOS64.txt",
                            "\xc3\x91"
                            "and\xc3\xba.txt",
                            "\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e\xe3\x81\xae\xe3\x83\x95\xe3\x82\xa1\xe3\x82\xa4"
                            "\xe3\x83\xab.txt",
                            "Emoji \xf0\x9f\x98\x80.txt", "EMPTY.TXT", "BIG.BIN", "Dir One", "MANY"})
        EXPECT_TRUE(have.count(name)) << name;
    if(GetParam().linux_written)
        EXPECT_TRUE(have.count("FRAG1.BIN") && have.count("FRAG2.BIN"));
    else
        for(const char *name : {"HIDDEN.TXT", "SYSTEM.SYS", "READONLY.TXT", "ARCHIVE.TXT"})
            EXPECT_TRUE(have.count(name)) << name;
}

TEST_P(UdfImage, ManyFiles)
{
    std::vector<std::string> names = m.list("MANY");
    ASSERT_EQ(names.size(), 300u);
    std::set<std::string> have(names.begin(), names.end());
    for(int n = 1; n <= 300; n++)
    {
        char name[64];
        snprintf(name, sizeof(name), "Entry number %04d of many.txt", n);
        EXPECT_TRUE(have.count(name)) << name;
    }

    std::vector<uint8_t> data = m.read_all("MANY\\Entry number 0123 of many.txt");
    EXPECT_EQ(std::string(data.begin(), data.end()), "123\r\n");
}

TEST_P(UdfImage, DirectorySeek)
{
    udfr_entry directory, entry, third;
    udfr_dir  *dir = nullptr;

    ASSERT_EQ(udfr_find(m.volume, "MANY", &directory), UDFR_OK);
    ASSERT_EQ(udfr_dir_open(m.volume, &directory, &dir), UDFR_OK);
    for(int i = 0; i < 3; i++) ASSERT_EQ(udfr_dir_read(dir, &third), UDFR_OK);
    while(udfr_dir_read(dir, &entry) == UDFR_OK) {}

    // Back to the third entry, as a search started again goes on from where it was.
    udfr_dir_seek(dir, third.position);
    ASSERT_EQ(udfr_dir_read(dir, &entry), UDFR_OK);
    EXPECT_STREQ(entry.name, third.name);
    EXPECT_EQ(entry.position, third.position);
    udfr_dir_seek(dir, 300);
    EXPECT_EQ(udfr_dir_read(dir, &entry), UDFR_END);
    udfr_dir_close(dir);
}

TEST_P(UdfImage, Files)
{
    std::vector<uint8_t> readme = m.read_all("README.TXT");
    EXPECT_EQ(std::string(readme.begin(), readme.end()), "DOS64 UDF test volume.\r\n");
    EXPECT_EQ(m.read_all("A long file name with spaces, for the UDF reader of DOS64.txt"), pattern(3000, 3));
    EXPECT_EQ(m.read_all("BIG.BIN"), pattern(1500000, 7));
    EXPECT_TRUE(m.read_all("EMPTY.TXT").empty());
    std::vector<uint8_t> deep = m.read_all("/Dir One/Dir Two/Deep file.txt");
    EXPECT_EQ(std::string(deep.begin(), deep.end()), "Three levels down.\r\n");
    std::vector<uint8_t> emoji = m.read_all("Emoji \xf0\x9f\x98\x80.txt");
    EXPECT_EQ(std::string(emoji.begin(), emoji.end()), "Surrogate pair.\r\n");
    if(GetParam().linux_written)
    {
        EXPECT_EQ(m.read_all("FRAG1.BIN"), frag(1));
        EXPECT_EQ(m.read_all("FRAG2.BIN"), frag(2));
    }
}

TEST_P(UdfImage, PartsOfFiles)
{
    udfr_entry entry;
    udfr_file *file;
    ASSERT_EQ(udfr_find(m.volume, "BIG.BIN", &entry), UDFR_OK);
    ASSERT_EQ(udfr_open(m.volume, &entry, &file), UDFR_OK);

    std::vector<uint8_t> big        = pattern(1500000, 7);
    const size_t         spans[][2] = {
        {      0,      1},
        {   1000,   5000},
        {   4095,      2},
        { 700001, 123457},
        {1499990,     10}
    };
    for(const auto &span : spans)
    {
        std::vector<uint8_t> data(span[1]);
        size_t               done = 0;
        ASSERT_EQ(udfr_read(file, span[0], data.data(), data.size(), &done), UDFR_OK);
        ASSERT_EQ(done, data.size());
        EXPECT_TRUE(std::equal(data.begin(), data.end(), big.begin() + span[0])) << span[0];
    }

    // At and past the end: what is left, then nothing.
    uint8_t buffer[100];
    size_t  done = 1;
    EXPECT_EQ(udfr_read(file, 1499950, buffer, sizeof(buffer), &done), UDFR_OK);
    EXPECT_EQ(done, 50u);
    EXPECT_EQ(udfr_read(file, 1500000, buffer, sizeof(buffer), &done), UDFR_OK);
    EXPECT_EQ(done, 0u);
    udfr_close(file);
}

TEST_P(UdfImage, Lookup)
{
    udfr_entry entry;

    // Ignoring case, in ASCII and in Latin-1, and by MS-DOS name.
    ASSERT_EQ(udfr_find(m.volume, "readme.txt", &entry), UDFR_OK);
    EXPECT_STREQ(entry.name, "README.TXT");
    ASSERT_EQ(udfr_find(m.volume,
                        "\xc3\xb1"
                        "AND\xc3\x9a.TXT",
                        &entry),
              UDFR_OK);
    EXPECT_STREQ(entry.name, "\xc3\x91"
                             "and\xc3\xba.txt");
    ASSERT_EQ(udfr_find(m.volume, "ALON#7#H.TXT", &entry), UDFR_OK);
    EXPECT_STREQ(entry.name, "A long file name with spaces, for the UDF reader of DOS64.txt");
    ASSERT_EQ(udfr_find(m.volume, "diro#043\\dirt#mqq\\deep#guw.txt", &entry), UDFR_OK);
    EXPECT_STREQ(entry.name, "Deep file.txt");
    EXPECT_STREQ(entry.dos_name, "DEEP#GUW.TXT");

    EXPECT_EQ(udfr_find(m.volume, "NOTHERE.TXT", &entry), UDFR_NOT_FOUND);
    EXPECT_EQ(udfr_find(m.volume, "README.TXT\\X", &entry), UDFR_NOT_DIRECTORY);

    udfr_dir  *dir;
    udfr_file *file;
    ASSERT_EQ(udfr_find(m.volume, "Dir One", &entry), UDFR_OK);
    EXPECT_EQ(udfr_open(m.volume, &entry, &file), UDFR_IS_DIRECTORY);
    ASSERT_EQ(udfr_find(m.volume, "README.TXT", &entry), UDFR_OK);
    EXPECT_EQ(udfr_dir_open(m.volume, &entry, &dir), UDFR_NOT_DIRECTORY);
}

TEST_P(UdfImage, Entries)
{
    udfr_entry entry;

    ASSERT_EQ(udfr_find(m.volume, "README.TXT", &entry), UDFR_OK);
    EXPECT_EQ(entry.size, 24u);
    EXPECT_EQ(entry.file_type, 5);
    EXPECT_FALSE(entry.attributes & (UDFR_ATTR_DIRECTORY | UDFR_ATTR_HIDDEN | UDFR_ATTR_SYSTEM));

    // 2021-06-15 12:34:56 UTC, in whatever zone it was recorded in.
    int minutes = entry.modified.hour * 60 + entry.modified.minute - entry.modified.offset;
    EXPECT_EQ(entry.modified.year, 2021);
    EXPECT_EQ(entry.modified.month, 6);
    EXPECT_EQ(entry.modified.day, 15);
    EXPECT_EQ(minutes, 12 * 60 + 34);
    EXPECT_EQ(entry.modified.second, 56);

    ASSERT_EQ(udfr_find(m.volume, "Dir One", &entry), UDFR_OK);
    EXPECT_TRUE(entry.attributes & UDFR_ATTR_DIRECTORY);
    EXPECT_EQ(entry.file_type, 4);
    EXPECT_STREQ(entry.dos_name, "DIRO#043");

    udfr_entry root;
    ASSERT_EQ(udfr_root(m.volume, &root), UDFR_OK);
    EXPECT_TRUE(root.attributes & UDFR_ATTR_DIRECTORY);

    if(!GetParam().linux_written)
    {
        ASSERT_EQ(udfr_find(m.volume, "HIDDEN.TXT", &entry), UDFR_OK);
        EXPECT_EQ(entry.attributes, UDFR_ATTR_HIDDEN);
        ASSERT_EQ(udfr_find(m.volume, "SYSTEM.SYS", &entry), UDFR_OK);
        EXPECT_EQ(entry.attributes, UDFR_ATTR_SYSTEM);
        ASSERT_EQ(udfr_find(m.volume, "READONLY.TXT", &entry), UDFR_OK);
        EXPECT_EQ(entry.attributes, UDFR_ATTR_READ_ONLY);
        ASSERT_EQ(udfr_find(m.volume, "ARCHIVE.TXT", &entry), UDFR_OK);
        EXPECT_EQ(entry.attributes, UDFR_ATTR_ARCHIVE);
        EXPECT_EQ(entry.modified.offset, 60);
    }
}

INSTANTIATE_TEST_SUITE_P(Images, UdfImage, testing::ValuesIn(cases),
                         [](const testing::TestParamInfo<Case> &info)
                         {
                             std::string name = info.param.image;
                             name = name.substr(0, name.find('.')) + "_" + std::to_string(info.param.sector_size);
                             for(char &c : name)
                                 if(c == '-') c = '_';
                             return name;
                         });

// The Metadata File unreadable: its mirror is read instead.
TEST(UdfMetadata, Mirror)
{
    for(const char *image : {"meta-250.img", "meta-260.img"})
    {
        Mounted m;
        ASSERT_TRUE(m.disk.load(image));
        m.disk.sector_size     = strcmp(image, "meta-250.img") ? 512 : 2048;
        m.disk.fail_file_types = {250};
        m.device               = m.disk.device();
        ASSERT_EQ(udfr_mount(&m.device, &m.volume), UDFR_OK) << image;
        EXPECT_GT(m.disk.failures, 0u);
        EXPECT_EQ(m.read_all("BIG.BIN"), pattern(1500000, 7));
        EXPECT_EQ(m.list("MANY").size(), 300u);
    }
}

// Neither copy readable: no volume.
TEST(UdfMetadata, NoMetadataFile)
{
    Mounted m;
    ASSERT_TRUE(m.disk.load("meta-250.img"));
    m.disk.fail_file_types = {250, 251};
    m.device               = m.disk.device();
    EXPECT_EQ(udfr_mount(&m.device, &m.volume), UDFR_CORRUPT);
}

TEST(UdfVolume, NotUdf)
{
    Disk disk;
    disk.bytes.assign(4 * 1024 * 1024, 0);
    disk.sector_size    = 512;
    udfr_device  device = disk.device();
    udfr_volume *volume = nullptr;
    EXPECT_EQ(udfr_mount(&device, &volume), UDFR_NOT_UDF);

    device.sector_size = 3000;
    EXPECT_EQ(udfr_mount(&device, &volume), UDFR_INVALID);
}

TEST(UdfVolume, ReadErrors)
{
    Mounted m;
    ASSERT_EQ(m.mount("hd-201.img", 512), UDFR_OK);
    udfr_entry entry;
    udfr_file *file;
    ASSERT_EQ(udfr_find(m.volume, "BIG.BIN", &entry), UDFR_OK);
    ASSERT_EQ(udfr_open(m.volume, &entry, &file), UDFR_OK);

    // The device failing: an error, not zeros.
    m.disk.bytes.resize(1024 * 1024);
    std::vector<uint8_t> data(entry.size);
    size_t               done = 0;
    EXPECT_EQ(udfr_read(file, 0, data.data(), data.size(), &done), UDFR_IO_ERROR);
    EXPECT_EQ(done, 0u);
    udfr_close(file);
    EXPECT_EQ(udfr_find(m.volume, "MANY\\Entry number 0001 of many.txt", &entry), UDFR_CORRUPT);
}

TEST(UdfNames, DosNames)
{
    struct
    {
        const char16_t *name;
        const char     *dos;
    } names[] = {
        {                                                   u"README.TXT",   "README.TXT"},
        {                                                   u"readme.txt",   "README.TXT"},
        {u"A long file name with spaces, for the UDF reader of DOS64.txt", "ALON#7#H.TXT"},
        {                                          u"\u00d1and\u00fa.txt", "_AND#QW0.TXT"},
        {                                         u"Emoji \U0001f600.txt", "EMOJ#JX3.TXT"},
        {                                                      u"Dir One",     "DIRO#043"},
        {                                                     u".profile",     "#18N.PRO"},
        {                                                          u"AUX",      "AUX#WO2"},
        {                                                        u"name.",     "NAME#23R"},
        {                                                    u"a+b=c.txt", "A_B_#H@3.TXT"},
        {                                u"Entry number 0001 of many.txt", "ENTR#LLK.TXT"},
    };

    for(const auto &n : names)
    {
        std::u16string        name(n.name);
        std::vector<uint16_t> units(name.begin(), name.end());
        char                  dos[UDFR_DOS_NAME];
        udfr_dos_name(units.data(), units.size(), dos);
        EXPECT_STREQ(dos, n.dos);
    }
}