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
 * @file codepage_tests.cpp
 * @brief Unit tests for short names in the active code page and its changes (D052).
 */

#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <fs/check.h>
#include <fs/format.h>
#include <fs/path.h>

#include "image.h"

namespace
{

// UTF-8 of the characters used: 0x9D is Ø in 850 and ¥ in 437; 0xBE is ¥ in 850.
#define O_SLASH "\xC3\x98"
#define YEN     "\xC2\xA5"

const nls_codepage *cp(uint16_t number) { return nls_codepage_find(number); }

const fs_driver *const all_drivers[] = {&fs_fat_driver, &fs_exfat_driver, nullptr};

/** A freshly formatted volume, mounted in a code page that the tests change. */
struct Volume
{
    Image      image;
    fs_volume *volume = nullptr;
    fs_entry   root{};

    Volume(bool exfat, uint16_t codepage)
    {
        image.bytes.assign(exfat ? 8 << 20 : 2 << 20, 0);

        fs_device device = image.device();

        device.codepage = cp(codepage);

        if(exfat)
        {
            fs_exfat_format_options options{};

            EXPECT_EQ(fs_exfat_format(&device, &options), FS_OK);
        }
        else
        {
            fs_fat_format_options options{};

            EXPECT_EQ(fs_fat_format(&device, &options), FS_OK);
        }

        mount(codepage);
    }

    ~Volume()
    {
        if(volume) fs_unmount(volume);
    }

    void mount(uint16_t codepage)
    {
        if(volume)
        {
            if(volume->driver->flush) volume->driver->flush(volume);

            fs_unmount(volume);
        }

        fs_device device = image.device();

        device.codepage = cp(codepage);
        ASSERT_EQ(fs_mount(&device, all_drivers, &volume), FS_OK);
        volume->driver->root(volume, &root);
    }

    fs_entry create(const fs_entry &directory, const char *name, uint8_t attributes = 0)
    {
        fs_entry made{};

        EXPECT_EQ(volume->driver->create(volume, &directory, name, attributes, &made), FS_OK) << name;
        return made;
    }

    /** The short name of the entry @p path names, or "<not found>". */
    std::string short_of(const char *path)
    {
        fs_entry entry;

        return fs_walk(volume, path, &entry) == FS_OK ? entry.short_name : "<not found>";
    }

    /** The short names of the root directory's entries, in directory order. */
    std::vector<std::string> listed()
    {
        std::vector<std::string> names;
        fs_dir                  *dir;
        fs_entry                 entry;

        EXPECT_EQ(volume->driver->dir_open(volume, &root, &dir), FS_OK);

        while(volume->driver->dir_read(dir, &entry) == FS_OK) names.push_back(entry.short_name);

        volume->driver->dir_close(dir);
        return names;
    }

    fs_check_report          report{};
    std::vector<std::string> problems, paths;

    fs_status check(uint16_t codepage)
    {
        if(volume->driver->flush) volume->driver->flush(volume);

        fs_device          device = image.device(true);
        fs_check_callbacks callbacks{};

        device.codepage = cp(codepage);
        problems.clear();
        paths.clear();
        callbacks.context = this;
        callbacks.problem = [](void *context, fs_check_area, const char *path, const char *text)
        { static_cast<Volume *>(context)->problems.push_back(std::string(path) + " " + text); };
        callbacks.file = [](void *context, const char *path, uint8_t, uint64_t, uint32_t)
        { static_cast<Volume *>(context)->paths.push_back(path); };

        return fs_check(&device, &report, &callbacks);
    }

    bool has_path(const std::string &path) const
    {
        for(const std::string &p : paths)
            if(p == path) return true;

        return false;
    }
};

}  // namespace

TEST(CodePage, FatShortNamesAreBytesReadInTheActiveCodePage)
{
    Volume v(false, 850);

    v.create(v.root, "S" O_SLASH ".TXT");
    EXPECT_EQ(v.short_of("\\S" O_SLASH ".TXT"), "S" O_SLASH ".TXT");

    // The same byte is the yen sign in 437: the name reads differently, and is found by its new characters.
    fs_set_codepage(v.volume, cp(437));
    EXPECT_EQ(v.short_of("\\S" YEN ".TXT"), "S" YEN ".TXT");
    EXPECT_EQ(v.short_of("\\s" YEN ".txt"), "S" YEN ".TXT");
    EXPECT_EQ(v.short_of("\\S" O_SLASH ".TXT"), "<not found>");

    // Back in 850 it reads as it was written.
    fs_set_codepage(v.volume, cp(850));
    EXPECT_EQ(v.short_of("\\s"
                         "\xC3\xB8"
                         ".txt"),
              "S" O_SLASH ".TXT")
        << "lower case o with stroke";

    // A volume mounted afresh in 437 reads the bytes the same way.
    v.mount(437);
    EXPECT_EQ(v.short_of("\\S" YEN ".TXT"), "S" YEN ".TXT");
}

TEST(CodePage, NewNamesAndAliasesUseTheActiveCodePage)
{
    Volume v(false, 437);

    // Ø is not in 437: the alias drops it; ¥ is, at 0x9D.
    v.create(v.root, "Caf" O_SLASH " long name.txt");
    v.create(v.root, "M" YEN ".TXT");
    EXPECT_EQ(v.short_of("\\Caf" O_SLASH " long name.txt"), "CAF_LO~1.TXT");
    EXPECT_EQ(v.short_of("\\M" YEN ".TXT"), "M" YEN ".TXT");

    // In 850 the same byte 0x9D of M¥.TXT is Ø; a new ¥ name gets 850's byte, 0xBE, and does not clash.
    fs_set_codepage(v.volume, cp(850));
    EXPECT_EQ(v.short_of("\\M" O_SLASH ".TXT"), "M" O_SLASH ".TXT");
    v.create(v.root, "M" YEN ".TXT");
    EXPECT_EQ(v.short_of("\\M" YEN ".TXT"), "M" YEN ".TXT");
    v.create(v.root, "Other " O_SLASH ".txt");
    EXPECT_EQ(v.short_of("\\Other " O_SLASH ".txt"), "OTHER" O_SLASH "~1.TXT");

    ASSERT_EQ(v.check(850), FS_OK);
    EXPECT_EQ(v.report.errors, 0u) << (v.problems.empty() ? "" : v.problems[0]);
    ASSERT_EQ(v.check(437), FS_OK);
    EXPECT_EQ(v.report.errors, 0u) << (v.problems.empty() ? "" : v.problems[0]);
}

TEST(CodePage, TypedNamesAreUpperCasedWithTheCodePage)
{
    Volume v(false, 850);

    v.create(v.root, "I.TXT");

    // 850's dotless i upper-cases to I in the code page's table, as DOS matched names.
    EXPECT_EQ(v.short_of("\\\xC4\xB1.txt"), "I.TXT");
    EXPECT_EQ(v.short_of("\\i.txt"), "I.TXT");
}

TEST(CodePage, FatLabelFollowsTheCodePage)
{
    Volume         v(false, 850);
    fs_volume_info info;

    ASSERT_EQ(v.volume->driver->set_label(v.volume, "DISK" O_SLASH), FS_OK);
    ASSERT_EQ(v.volume->driver->info(v.volume, &info), FS_OK);
    EXPECT_STREQ(info.label, "DISK" O_SLASH);

    fs_set_codepage(v.volume, cp(437));
    ASSERT_EQ(v.volume->driver->info(v.volume, &info), FS_OK);
    EXPECT_STREQ(info.label, "DISK" YEN);

    // CHKDSK reports the label and the paths in the code page it is given.
    v.create(v.root, "F" YEN ".TXT");
    ASSERT_EQ(v.check(437), FS_OK);
    EXPECT_STREQ(v.report.label, "DISK" YEN);
    EXPECT_TRUE(v.has_path("\\F" YEN ".TXT"));
    ASSERT_EQ(v.check(850), FS_OK);
    EXPECT_STREQ(v.report.label, "DISK" O_SLASH);
    EXPECT_TRUE(v.has_path("\\F" O_SLASH ".TXT"));
}

TEST(CodePage, PathsAreWrittenAnewForTheNewCodePage)
{
    Volume v(false, 850);

    fs_entry dir  = v.create(v.root, "D" O_SLASH, FS_ATTR_DIRECTORY);
    fs_entry sub  = v.create(dir, "Long " O_SLASH " name", FS_ATTR_DIRECTORY);
    fs_entry deep = v.create(sub, "E" O_SLASH, FS_ATTR_DIRECTORY);
    (void)deep;

    char out[FS_PATH_MAX];

    fs_set_codepage(v.volume, cp(437));
    ASSERT_EQ(fs_walk_recode(v.volume, cp(850), "\\D" O_SLASH "\\Long " O_SLASH " name\\E" O_SLASH, out, sizeof(out)),
              FS_OK);
    EXPECT_STREQ(out, "\\D" YEN "\\Long " O_SLASH " name\\E" YEN);

    // The short name of the long one is written by its bytes too.
    ASSERT_EQ(fs_walk_recode(v.volume, cp(850), "\\D" O_SLASH "\\LONG" O_SLASH "N~1", out, sizeof(out)), FS_OK);
    EXPECT_STREQ(out, "\\D" YEN "\\LONG" YEN "N~1");

    ASSERT_EQ(fs_walk_recode(v.volume, cp(850), "\\", out, sizeof(out)), FS_OK);
    EXPECT_STREQ(out, "\\");
    EXPECT_EQ(fs_walk_recode(v.volume, cp(850), "\\GONE", out, sizeof(out)), FS_NOT_FOUND);
    EXPECT_EQ(v.volume->device.codepage, cp(437));
}

TEST(CodePage, ExfatShortNamesWrittenInAnotherCodePage)
{
    Volume v(true, 850);

    // Ø.TXT's alias is byte 0x9D; ¥.TXT's, in 850, is 0xBE: in 437 the long name ¥.TXT would be 0x9D.
    v.create(v.root, O_SLASH ".TXT");
    v.create(v.root, YEN ".TXT");
    EXPECT_EQ(v.short_of("\\" O_SLASH ".TXT"), O_SLASH ".TXT");

    // In 437 the file keeps its bytes: Ø.TXT's short name reads ¥.TXT, and the long name ¥.TXT keeps 0xBE.
    v.mount(437);
    EXPECT_EQ(v.short_of("\\" O_SLASH ".TXT"), YEN ".TXT");
    EXPECT_EQ(v.short_of("\\" YEN ".TXT"), "\xE2\x95\x9B.TXT") << "0xBE is a box drawing character in 437";

    std::vector<std::string> names = v.listed();

    EXPECT_EQ(names.size(), 2u);

    // Neither code page finds anything wrong with records another code page wrote.
    ASSERT_EQ(v.check(437), FS_OK);
    EXPECT_EQ(v.report.errors, 0u) << (v.problems.empty() ? "" : v.problems[0]);
    ASSERT_EQ(v.check(850), FS_OK);
    EXPECT_EQ(v.report.errors, 0u) << (v.problems.empty() ? "" : v.problems[0]);

    // A name made in 437 does not take a short name another entry has.
    v.create(v.root, YEN "2.TXT");
    EXPECT_EQ(v.short_of("\\" YEN "2.TXT"), YEN "2.TXT");
    ASSERT_EQ(v.check(437), FS_OK);
    EXPECT_EQ(v.report.errors, 0u) << (v.problems.empty() ? "" : v.problems[0]);
}

TEST(CodePage, DoubleByteShortNames)
{
    // The pairs of code page 932, from the build's DBCS.SYS, for lib/fs (D056).
    std::ifstream         in(DOS64_DBCS_SYS, std::ios::binary);
    std::vector<uint8_t>  bytes(std::istreambuf_iterator<char>(in), {});
    std::vector<uint16_t> file((bytes.size() + 1) / 2);
    nls_dbcs              cp932{};

    std::memcpy(file.data(), bytes.data(), bytes.size());
    ASSERT_TRUE(nls_dbcs_find(file.data(), bytes.size(), 932, &cp932));
    nls_dbcs_register(932, &cp932);

    Volume v(false, 932);

    // 8.3 names of pairs are short names alone; longer ones get aliases of whole characters.
    v.create(v.root, "日本.TXT");
    v.create(v.root, "餌.TXT");
    v.create(v.root, "日本語のファイル.txt");
    EXPECT_EQ(v.short_of("\\日本.TXT"), "日本.TXT");
    EXPECT_EQ(v.short_of("\\日本.txt"), "日本.TXT");
    EXPECT_EQ(v.short_of("\\餌.TXT"), "餌.TXT") << "its trail byte is a lower case a";
    EXPECT_EQ(v.short_of("\\日本語のファイル.txt"), "日本語~1.TXT");
    EXPECT_EQ(v.short_of("\\日本語~1.TXT"), "日本語~1.TXT");

    // A label of pairs.
    fs_volume_info info;

    ASSERT_EQ(v.volume->driver->set_label(v.volume, "日本語"), FS_OK);
    ASSERT_EQ(v.volume->driver->info(v.volume, &info), FS_OK);
    EXPECT_STREQ(info.label, "日本語");

    ASSERT_EQ(v.check(932), FS_OK);
    EXPECT_EQ(v.report.errors, 0u) << (v.problems.empty() ? "" : v.problems[0]);
    EXPECT_STREQ(v.report.label, "日本語");

    // The current directory's path follows a change to 437 by its bytes, and back.
    v.create(v.root, "漢字", FS_ATTR_DIRECTORY);

    char path[FS_PATH_MAX], back[FS_PATH_MAX];

    fs_set_codepage(v.volume, cp(437));
    ASSERT_EQ(fs_walk_recode(v.volume, cp(932), "\\漢字", path, sizeof(path)), FS_OK);
    EXPECT_STRNE(path, "\\漢字");
    fs_set_codepage(v.volume, cp(932));
    ASSERT_EQ(fs_walk_recode(v.volume, cp(437), path, back, sizeof(back)), FS_OK);
    EXPECT_STREQ(back, "\\漢字");

    nls_dbcs_register(932, nullptr);
}