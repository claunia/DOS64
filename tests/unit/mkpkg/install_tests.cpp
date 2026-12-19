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
 * @file install_tests.cpp
 * @brief Tests of mkpkg's installing of a repository's packages into a directory, as the images are made.
 */

#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

#include <fcntl.h>
#include <unistd.h>

#include <pkg/index.h>
#include <pkg/manifest.h>
#include <pkg/zip.h>

#include "index.h"
#include "install.h"

namespace
{
struct Directory
{
    std::string path;

    Directory()
    {
        char name[] = "/tmp/dos64-install-XXXXXX";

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

/** DOS64's package @p name at @p path, holding @p files, needing @p depends when not empty. */
void package(const std::string &path, const char *name, const char *depends,
             const std::map<std::string, std::string> &files)
{
    pkg_manifest m;

    pkg_manifest_init(&m);
    std::snprintf(m.name, sizeof(m.name), "%s", name);
    std::snprintf(m.version, sizeof(m.version), "1.0");

    for(auto &[file, data] : files)
    {
        uint8_t digest[32];

        pkg_sha256(data.data(), data.size(), digest);
        pkg_manifest_add_file(&m, file.c_str(), data.size(), digest, false);
    }

    char       *formatted = pkg_manifest_format(&m);
    std::string manifest  = formatted;

    std::free(formatted);
    pkg_manifest_free(&m);

    if(*depends) manifest.replace(manifest.find("[Package]") + 9, 0, std::string("\r\nDepends=") + depends);

    int            fd = open(path.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0644);
    pkg_zip_writer w;
    pkg_zip_time   when{2026, 12, 19, 12, 0, 0};
    Text           t{manifest};

    ASSERT_GE(fd, 0);
    ASSERT_EQ(pkg_zip_create(&w, write_at, &fd, 3), PKG_ZIP_OK);
    ASSERT_EQ(pkg_zip_add(&w, PKG_MANIFEST_FILE, 0x20, &when, Text::give, &t), PKG_ZIP_OK);

    for(auto &[file, data] : files)
    {
        Text d{data};

        ASSERT_EQ(pkg_zip_add(&w, file.c_str(), 0x20, &when, Text::give, &d), PKG_ZIP_OK);
    }

    ASSERT_EQ(pkg_zip_finish(&w, nullptr), PKG_ZIP_OK);
    close(fd);
}

/** A repository of DOS64, and TOOLS, which needs it, indexed. */
void repository(const std::string &path)
{
    package(path + "/DOS64.PKG", "DOS64", "",
            {
                {      "DOS64.SYS",  "kernel"},
                {"DOS64\\EDIT.EXE", "MZ edit"}
    });
    package(path + "/TOOLS.PKG", "TOOLS", "DOS64",
            {
                {"TOOLS\\TOOL.EXE", "MZ tool"}
    });

    pkg_index index;
    char      error[512];

    ASSERT_TRUE(mkpkg_index_directory(path.c_str(), "Test", &index, error, sizeof(error))) << error;

    char *text = pkg_index_format(&index);

    std::ofstream(path + "/" PKG_INDEX_FILE, std::ios::binary) << text;
    std::free(text);
    pkg_index_free(&index);
}

std::string contents(const std::string &path)
{
    std::ifstream     in(path, std::ios::binary);
    std::stringstream s;

    s << in.rdbuf();
    return s.str();
}
}  // namespace

TEST(MkpkgInstall, WhatIsNamedAndWhatItNeeds)
{
    Directory repo, root;
    char      error[512];

    repository(repo.path);

    const char *names[] = {"TOOLS"};

    ASSERT_TRUE(mkpkg_install(repo.path.c_str(), root.path.c_str(), names, 1, error, sizeof(error))) << error;
    EXPECT_EQ(contents(root.path + "/DOS64.SYS"), "kernel");
    EXPECT_EQ(contents(root.path + "/DOS64/EDIT.EXE"), "MZ edit");
    EXPECT_EQ(contents(root.path + "/TOOLS/TOOL.EXE"), "MZ tool");

    // Recorded as PKG records them.
    EXPECT_NE(contents(root.path + "/DOS64/PACKAGES/DOS64.INI").find("Name=DOS64"), std::string::npos);
    EXPECT_NE(contents(root.path + "/DOS64/PACKAGES/TOOLS.INI").find("TOOLS\\TOOL.EXE"), std::string::npos);
}

TEST(MkpkgInstall, AllOrOne)
{
    Directory repo, all, one;
    char      error[512];

    repository(repo.path);

    // Every package when none is named; DOS64 alone when it is.
    ASSERT_TRUE(mkpkg_install(repo.path.c_str(), all.path.c_str(), nullptr, 0, error, sizeof(error))) << error;
    EXPECT_EQ(contents(all.path + "/TOOLS/TOOL.EXE"), "MZ tool");

    const char *names[] = {"DOS64"};

    ASSERT_TRUE(mkpkg_install(repo.path.c_str(), one.path.c_str(), names, 1, error, sizeof(error))) << error;
    EXPECT_EQ(contents(one.path + "/DOS64.SYS"), "kernel");
    EXPECT_EQ(access((one.path + "/TOOLS").c_str(), F_OK), -1);

    const char *missing[] = {"NONE"};

    EXPECT_FALSE(mkpkg_install(repo.path.c_str(), one.path.c_str(), missing, 1, error, sizeof(error)));
    EXPECT_FALSE(mkpkg_install((repo.path + "/nothing").c_str(), one.path.c_str(), nullptr, 0, error, sizeof(error)));
}