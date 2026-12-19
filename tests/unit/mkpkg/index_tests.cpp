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
 * @file index_tests.cpp
 * @brief Tests of mkpkg's repository indexes: a directory of DOS64's and FreeDOS's packages indexed.
 */

#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

#include <fcntl.h>
#include <unistd.h>

#include <pkg/zip.h>

#include "index.h"

namespace
{
struct Directory
{
    std::string path;

    Directory()
    {
        char name[] = "/tmp/dos64-index-XXXXXX";

        path = mkdtemp(name) ? name : "";
    }

    ~Directory() { std::system(("rm -rf " + path).c_str()); }
};

bool write_at(void *context, uint64_t offset, const void *buffer, size_t size)
{ return pwrite(*static_cast<int *>(context), buffer, size, (off_t)offset) == (ssize_t)size; }

struct Text
{
    std::string text;
    size_t      at = 0;

    static bool give(void *context, void *buffer, size_t size, size_t *done)
    {
        auto *t = static_cast<Text *>(context);

        *done = std::min(size, t->text.size() - t->at);
        std::memcpy(buffer, t->text.data() + t->at, *done);
        t->at += *done;
        return true;
    }
};

/** An archive at @p path holding @p files, name then contents. */
void archive(const std::string &path, std::initializer_list<std::pair<const char *, const char *>> files)
{
    int            fd = open(path.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0644);
    pkg_zip_writer w;
    pkg_zip_time   when{2026, 12, 19, 12, 0, 0};

    ASSERT_GE(fd, 0);
    ASSERT_EQ(pkg_zip_create(&w, write_at, &fd, 3), PKG_ZIP_OK);

    for(auto &[name, text] : files)
    {
        Text t{text};

        ASSERT_EQ(pkg_zip_add(&w, name, 0x20, &when, Text::give, &t), PKG_ZIP_OK);
    }

    ASSERT_EQ(pkg_zip_finish(&w, nullptr), PKG_ZIP_OK);
    close(fd);
}
}  // namespace

TEST(MkpkgIndex, DosAndFreeDosTogether)
{
    Directory d;

    archive(d.path + "/TOOLS.PKG",
            {
                {    "PACKAGE.INI", "[Package]\nName=TOOLS\nVersion=1.2\nTitle=Tools\nDepends=DOS64\n[Files]\n"},
                {"DOS64\\TOOL.EXE",                                                                        "MZ"},
    });
    archive(d.path + "/edlin.zip",
            {
                { "APPINFO\\EDLIN.DE",                                                      "translation"},
                {"APPINFO\\EDLIN.LSM", "Begin3\nTitle: EDLIN\nVersion: 2.24\nDescription: Line editor\n"
 "Copying-policy: GPL\nEnd\n"                                      },
                {    "BIN\\EDLIN.EXE",                                                               "MZ"},
    });
    std::ofstream(d.path + "/README.TXT") << "not a package";

    pkg_index index;
    char      error[512];

    ASSERT_TRUE(mkpkg_index_directory(d.path.c_str(), "Test", &index, error, sizeof(error))) << error;
    EXPECT_STREQ(index.title, "Test");
    ASSERT_EQ(index.count, 2u);

    // In name order.
    const pkg_index_entry &edlin = index.entries[0], &tools = index.entries[1];

    EXPECT_STREQ(edlin.name, "EDLIN");
    EXPECT_EQ(edlin.kind, PKG_KIND_FREEDOS);
    EXPECT_STREQ(edlin.version, "2.24");
    EXPECT_STREQ(edlin.file, "edlin.zip");
    EXPECT_STREQ(edlin.description, "Line editor");
    EXPECT_STREQ(edlin.licenses, "GPL");
    EXPECT_STREQ(edlin.group, "FreeDOS");

    EXPECT_STREQ(tools.name, "TOOLS");
    EXPECT_EQ(tools.kind, PKG_KIND_DOS64);
    EXPECT_STREQ(tools.version, "1.2");
    ASSERT_EQ(tools.depend_count, 1u);
    EXPECT_STREQ(tools.depends[0].name, "DOS64");

    // The size and SHA-256 are the archive's.
    std::ifstream in(d.path + "/TOOLS.PKG", std::ios::binary | std::ios::ate);

    EXPECT_EQ(tools.size, (uint64_t)in.tellg());

    char *text = pkg_index_format(&index);

    ASSERT_NE(text, nullptr);
    EXPECT_NE(std::strstr(text, "Kind=FreeDOS"), nullptr);
    std::free(text);
    pkg_index_free(&index);
}

TEST(MkpkgIndex, BadPackages)
{
    pkg_index index;
    char      error[512];

    {
        Directory d;

        archive(d.path + "/NOLSM.ZIP", {
                                           {"BIN\\X.EXE", "MZ"}
        });
        EXPECT_FALSE(mkpkg_index_directory(d.path.c_str(), nullptr, &index, error, sizeof(error)));
        EXPECT_STREQ(error, "NOLSM.ZIP: a FreeDOS package has APPINFO\\NAME.LSM, and this one has none");
    }

    {
        Directory d;

        archive(d.path + "/WRONG.PKG", {
                                           {"PACKAGE.INI", "[Package]\nName=RIGHT\nVersion=1\n"}
        });
        EXPECT_FALSE(mkpkg_index_directory(d.path.c_str(), nullptr, &index, error, sizeof(error)));
        EXPECT_STREQ(error, "WRONG.PKG: the package's file is not named as its manifest names it");
    }

    {
        Directory d;

        std::ofstream(d.path + "/BROKEN.PKG") << "not a ZIP";
        EXPECT_FALSE(mkpkg_index_directory(d.path.c_str(), nullptr, &index, error, sizeof(error)));
        EXPECT_STREQ(error, "BROKEN.PKG: is not a ZIP archive that DOS64 reads");
    }
}