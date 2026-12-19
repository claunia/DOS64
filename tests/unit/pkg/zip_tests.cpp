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
 * @file zip_tests.cpp
 * @brief Tests of lib/pkg's ZIP archives: what is written with Zstandard reads back the same, archives that other
 * tools make with deflate are read, and damaged or dangerous ones are refused.
 */

#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <random>
#include <string>
#include <vector>

#include <unistd.h>

#include <pkg/zip.h>

namespace
{
/** An archive in memory. */
struct Memory
{
    std::vector<uint8_t> bytes;

    static bool read(void *context, uint64_t offset, void *buffer, size_t size)
    {
        auto *m = static_cast<Memory *>(context);

        if(offset + size > m->bytes.size()) return false;

        std::memcpy(buffer, m->bytes.data() + offset, size);
        return true;
    }

    static bool write(void *context, uint64_t offset, const void *buffer, size_t size)
    {
        auto *m = static_cast<Memory *>(context);

        if(offset + size > m->bytes.size()) m->bytes.resize(offset + size);

        std::memcpy(m->bytes.data() + offset, buffer, size);
        return true;
    }
};

/** A file's data, given in pieces of any size. */
struct Data
{
    const std::string *text;
    size_t             at = 0;

    static bool give(void *context, void *buffer, size_t size, size_t *done)
    {
        auto  *d = static_cast<Data *>(context);
        size_t n = std::min(size, d->text->size() - d->at);

        std::memcpy(buffer, d->text->data() + d->at, n);
        d->at += n;
        *done = n;
        return true;
    }
};

bool collect(void *context, const void *data, size_t size)
{
    static_cast<std::string *>(context)->append(static_cast<const char *>(data), size);
    return true;
}

std::string random_bytes(size_t size, unsigned seed)
{
    std::mt19937 random(seed);
    std::string  s(size, '\0');

    for(auto &c : s) c = (char)random();

    return s;
}

std::string text(size_t size)
{
    std::string s;

    while(s.size() < size) s += "DOS64 installs and removes packages. ";

    s.resize(size);
    return s;
}

const pkg_zip_time when = {2026, 12, 19, 13, 45, 31};

/** Files to put in an archive, by name. */
std::map<std::string, std::string> sample()
{
    return {
        {"DOS64.SYS", random_bytes(300000, 1)},
        {"DOS64\\EDIT.EXE", text(2500000)},
        {"DOS64\\EMPTY.TXT", ""},
        {"DOS64\\NLS\\\xC3\x91"
         "and\xC3\xBA.TXT", "y\xC3\xB1"},
        {"DEV\\BIN\\CLANG.EXE", random_bytes(3000000, 2)},
        // Sizes that fill a decoder's buffer exactly at the end, which libarchive reads only with the skippable frame.
        {"DOS64\\EXACT.EXE", text(262144)},
        {"DOS64\\BLOCK.BIN", random_bytes(131072, 4)},
    };
}

Memory make(const std::map<std::string, std::string> &files, bool with_directory = true)
{
    Memory         m;
    pkg_zip_writer w;

    EXPECT_EQ(pkg_zip_create(&w, Memory::write, &m, 3), PKG_ZIP_OK);

    if(with_directory) EXPECT_EQ(pkg_zip_add(&w, "DOS64\\NLS", 0, &when, nullptr, nullptr), PKG_ZIP_OK);

    for(auto &[name, data] : files)
    {
        Data d{&data};

        EXPECT_EQ(pkg_zip_add(&w, name.c_str(), name == "DOS64.SYS" ? 0x07 : 0x20, &when, Data::give, &d), PKG_ZIP_OK)
            << name;
    }

    uint64_t size;

    EXPECT_EQ(pkg_zip_finish(&w, &size), PKG_ZIP_OK);
    EXPECT_EQ(size, m.bytes.size());
    return m;
}

bool have(const char *tool)
{ return std::system((std::string("command -v ") + tool + " > /dev/null 2>&1").c_str()) == 0; }

std::string temporary_directory()
{
    char path[] = "/tmp/dos64-pkg-XXXXXX";

    return mkdtemp(path) ? path : "";
}
}  // namespace

TEST(PkgZip, WrittenThenRead)
{
    auto    files = sample();
    Memory  m     = make(files);
    pkg_zip zip;

    ASSERT_EQ(pkg_zip_open(&zip, Memory::read, &m, m.bytes.size()), PKG_ZIP_OK);
    ASSERT_EQ(zip.count, files.size() + 1);

    const pkg_zip_entry *directory = pkg_zip_find(&zip, "dos64/nls");

    ASSERT_NE(directory, nullptr);
    EXPECT_TRUE(directory->directory);
    EXPECT_EQ(directory->attributes & 0x10, 0x10);

    for(auto &[name, data] : files)
    {
        const pkg_zip_entry *e = pkg_zip_find(&zip, name.c_str());

        ASSERT_NE(e, nullptr) << name;
        EXPECT_FALSE(e->directory);
        EXPECT_EQ(e->method, data.empty() ? PKG_ZIP_STORED : PKG_ZIP_ZSTD) << name;
        EXPECT_EQ(e->size, data.size());
        EXPECT_EQ(e->time.year, 2026);
        EXPECT_EQ(e->time.second, 30);  // To two seconds.

        std::string back;

        ASSERT_EQ(pkg_zip_extract(&zip, e, collect, &back), PKG_ZIP_OK) << name;
        EXPECT_EQ(back, data) << name;
    }

    EXPECT_EQ(pkg_zip_find(&zip, "DOS64.SYS")->attributes, 0x07);
    EXPECT_LT(pkg_zip_find(&zip, "DOS64\\EDIT.EXE")->compressed, 10000u);

    pkg_zip_status status;
    char          *small = pkg_zip_extract_text(&zip,
                                                pkg_zip_find(&zip, "DOS64\\NLS\\\xC3\x91"
                                                                   "and\xC3\xBA.TXT"),
                                                100, &status);

    ASSERT_NE(small, nullptr);
    EXPECT_STREQ(small, "y\xC3\xB1");
    std::free(small);
    EXPECT_EQ(pkg_zip_extract_text(&zip, pkg_zip_find(&zip, "DOS64.SYS"), 1000, &status), nullptr);
    pkg_zip_close(&zip);
}

TEST(PkgZip, Stopped)
{
    Memory  m = make(sample());
    pkg_zip zip;

    ASSERT_EQ(pkg_zip_open(&zip, Memory::read, &m, m.bytes.size()), PKG_ZIP_OK);

    auto stop = [](void *, const void *, size_t) { return false; };

    EXPECT_EQ(pkg_zip_extract(&zip, pkg_zip_find(&zip, "DEV\\BIN\\CLANG.EXE"), stop, nullptr), PKG_ZIP_STOPPED);
    pkg_zip_close(&zip);
}

TEST(PkgZip, Damaged)
{
    auto    files = sample();
    Memory  m     = make(files);
    pkg_zip zip;

    // A byte of the data changed: the data no longer decompresses, or does not match its checksum.
    Memory changed = m;

    ASSERT_EQ(pkg_zip_open(&zip, Memory::read, &changed, changed.bytes.size()), PKG_ZIP_OK);

    const pkg_zip_entry *e = pkg_zip_find(&zip, "DOS64.SYS");

    changed.bytes[e->local + 30 + 9 + e->compressed / 2] ^= 0x55;

    std::string back;
    auto        status = pkg_zip_extract(&zip, e, collect, &back);

    EXPECT_TRUE(status == PKG_ZIP_CORRUPT || status == PKG_ZIP_BAD_CRC) << status;
    pkg_zip_close(&zip);

    // Cut short: the end record is gone.
    Memory cut = m;

    cut.bytes.resize(cut.bytes.size() - 10);
    EXPECT_EQ(pkg_zip_open(&zip, Memory::read, &cut, cut.bytes.size()), PKG_ZIP_NOT_ZIP);

    Memory none;

    none.bytes.assign(100, 0);
    EXPECT_EQ(pkg_zip_open(&zip, Memory::read, &none, none.bytes.size()), PKG_ZIP_NOT_ZIP);
}

TEST(PkgZip, NamesOutsideAreRefused)
{
    // A hostile archive's names, which would put a file outside where it is unpacked, put in place of a harmless one of
    // the same length in both headers.
    for(const char *bad : {"../AAAAAAAAAAAA", "A/../../XXXXXXX", "/AAAAAAAAAAAAAA", "C:AAAAAAAAAAAAA"})
    {
        Memory m = make(
            {
                {"AAAAAAAAAAAAAAA", "x"}
        },
            false);

        ASSERT_EQ(std::strlen(bad), 15u);

        for(size_t at = 0; at + 15 <= m.bytes.size(); at++)
            if(!std::memcmp(m.bytes.data() + at, "AAAAAAAAAAAAAAA", 15)) std::memcpy(m.bytes.data() + at, bad, 15);

        pkg_zip zip;

        EXPECT_EQ(pkg_zip_open(&zip, Memory::read, &m, m.bytes.size()), PKG_ZIP_CORRUPT) << bad;
    }

    // And the writer refuses to make them.
    Memory         m;
    pkg_zip_writer w;
    std::string    data = "x";
    Data           d{&data};

    ASSERT_EQ(pkg_zip_create(&w, Memory::write, &m, 3), PKG_ZIP_OK);
    EXPECT_EQ(pkg_zip_add(&w, "..\\X", 0, &when, Data::give, &d), PKG_ZIP_CORRUPT);
    pkg_zip_abandon(&w);
}

TEST(PkgZip, OthersReadOurs)
{
    // bsdtar reads ZIPs with Zstandard when libarchive has it; skipped without it.
    if(!have("bsdtar")) GTEST_SKIP() << "bsdtar is not installed";

    auto        files = sample();
    Memory      m     = make(files);
    std::string dir = temporary_directory(), zip = dir + "/OURS.PKG";

    ASSERT_FALSE(dir.empty());
    std::ofstream(zip, std::ios::binary).write((const char *)m.bytes.data(), (std::streamsize)m.bytes.size());

    ASSERT_EQ(std::system(("cd " + dir + " && bsdtar -xf OURS.PKG 2> err.txt").c_str()), 0);

    for(auto &[name, data] : files)
    {
        std::string path = dir + "/" + name;

        for(char &c : path)
            if(c == '\\') c = '/';

        std::ifstream in(path, std::ios::binary);
        std::string   back((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

        EXPECT_EQ(back, data) << name;
    }

    std::system(("rm -rf " + dir).c_str());
}

TEST(PkgZip, WeReadDeflate)
{
    // Info-ZIP's zip makes ZIPs with deflate, as FreeDOS's packages are.
    if(!have("zip")) GTEST_SKIP() << "zip is not installed";

    std::string dir = temporary_directory();

    ASSERT_FALSE(dir.empty());
    ASSERT_EQ(std::system(("mkdir -p " + dir + "/src/APPINFO " + dir + "/src/BIN").c_str()), 0);

    std::map<std::string, std::string> files = {
        {"APPINFO/EDLIN.LSM", "Begin3\r\nTitle: edlin\r\nVersion: 2.24\r\nEnd\r\n"},
        {"BIN/EDLIN.EXE", random_bytes(200000, 3)},
        {"BIN/TEXT.TXT", text(300000)},
    };

    for(auto &[name, data] : files) std::ofstream(dir + "/src/" + name, std::ios::binary) << data;

    ASSERT_EQ(std::system(("cd " + dir + "/src && zip -q -r ../EDLIN.ZIP APPINFO BIN").c_str()), 0);

    std::ifstream in(dir + "/EDLIN.ZIP", std::ios::binary);
    Memory        m;

    m.bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());

    pkg_zip zip;

    ASSERT_EQ(pkg_zip_open(&zip, Memory::read, &m, m.bytes.size()), PKG_ZIP_OK);
    EXPECT_TRUE(pkg_zip_find(&zip, "APPINFO")->directory);

    for(auto &[name, data] : files)
    {
        const pkg_zip_entry *e = pkg_zip_find(&zip, name.c_str());
        std::string          back;

        ASSERT_NE(e, nullptr) << name;
        EXPECT_EQ(pkg_zip_extract(&zip, e, collect, &back), PKG_ZIP_OK) << name;
        EXPECT_EQ(back, data) << name;
    }

    EXPECT_EQ(pkg_zip_find(&zip, "BIN\\TEXT.TXT")->method, PKG_ZIP_DEFLATE);
    pkg_zip_close(&zip);
    std::system(("rm -rf " + dir).c_str());
}

TEST(PkgZip, Gunzip)
{
    // As a FreeDOS repository's index.gz, made by gzip.
    if(!have("gzip")) GTEST_SKIP() << "gzip is not installed";

    std::string dir = temporary_directory();

    ASSERT_FALSE(dir.empty());

    std::string data = text(100000);

    std::ofstream(dir + "/index", std::ios::binary) << data;
    ASSERT_EQ(std::system(("gzip -9 " + dir + "/index").c_str()), 0);

    std::ifstream     in(dir + "/index.gz", std::ios::binary);
    std::vector<char> gz((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    size_t            size = 0;
    char             *back = pkg_gunzip(gz.data(), gz.size(), 1u << 20, &size);

    ASSERT_NE(back, nullptr);
    EXPECT_EQ(std::string(back, size), data);
    std::free(back);

    // Too big for what is allowed, cut short, or not gzip at all.
    EXPECT_EQ(pkg_gunzip(gz.data(), gz.size(), 1000, nullptr), nullptr);
    EXPECT_EQ(pkg_gunzip(gz.data(), gz.size() / 2, 1u << 20, nullptr), nullptr);
    EXPECT_EQ(pkg_gunzip(data.data(), 1000, 1u << 20, nullptr), nullptr);
    std::system(("rm -rf " + dir).c_str());
}

TEST(PkgZip, StoredAndItsChecksum)
{
    // A stored entry, as zip -0 makes it, read; then a byte of it changed, which only the CRC-32 shows.
    if(!have("zip")) GTEST_SKIP() << "zip is not installed";

    std::string dir = temporary_directory(), data = text(5000);

    ASSERT_FALSE(dir.empty());
    std::ofstream(dir + "/README.TXT", std::ios::binary) << data;
    ASSERT_EQ(std::system(("cd " + dir + " && zip -q -0 STORED.ZIP README.TXT").c_str()), 0);

    std::ifstream in(dir + "/STORED.ZIP", std::ios::binary);
    Memory        m;
    pkg_zip       zip;
    std::string   back;

    m.bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    std::system(("rm -rf " + dir).c_str());

    ASSERT_EQ(pkg_zip_open(&zip, Memory::read, &m, m.bytes.size()), PKG_ZIP_OK);

    const pkg_zip_entry *e = pkg_zip_find(&zip, "README.TXT");

    ASSERT_NE(e, nullptr);
    EXPECT_EQ(e->method, PKG_ZIP_STORED);
    ASSERT_EQ(pkg_zip_extract(&zip, e, collect, &back), PKG_ZIP_OK);
    EXPECT_EQ(back, data);

    size_t at = std::string((const char *)m.bytes.data(), m.bytes.size()).find(data.substr(1000, 40));

    ASSERT_NE(at, std::string::npos);
    m.bytes[at] ^= 1;
    back.clear();
    EXPECT_EQ(pkg_zip_extract(&zip, e, collect, &back), PKG_ZIP_BAD_CRC);
    pkg_zip_close(&zip);
}