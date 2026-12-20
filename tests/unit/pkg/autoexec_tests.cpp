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
 * @file autoexec_tests.cpp
 * @brief Tests of PKG's lines in AUTOEXEC.BAT that put \FREEDOS\BIN and \APPS\BIN on the PATH (D214, D247).
 *
 * The drive is C:, and C:\AUTOEXEC.BAT is a file of that name in a directory of the test's own, made current.
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include <gtest/gtest.h>
#include <unistd.h>

extern "C"
{
#include "pkg.h"
}

/** DOS64's call, which PKG uses to delete a file it left empty, as the host deletes one. */
extern "C" int64_t dos64_delete(const char *path) { return std::remove(path) == 0 ? 0 : -1; }

namespace
{
const char *const autoexec = "C:\\AUTOEXEC.BAT";

class Autoexec : public testing::Test
{
protected:
    void SetUp() override
    {
        previous = std::filesystem::current_path();
        directory =
            std::filesystem::temp_directory_path() / ("dos64-autoexec-" + std::to_string(static_cast<long>(getpid())));
        std::filesystem::create_directories(directory);
        std::filesystem::current_path(directory);

        s = static_cast<pkg_state *>(std::calloc(1, sizeof(pkg_state)));
        ASSERT_NE(s, nullptr);
        s->drive = 'C';
    }

    void TearDown() override
    {
        for(uint32_t i = 0; i < s->db.count; i++) std::free(s->db.records[i].manifest.files);

        std::free(s->db.records);
        std::free(s);
        std::filesystem::current_path(previous);
        std::filesystem::remove_all(directory);
    }

    /** Installs a package of @p kind with one file at @p path. */
    void install(pkg_kind kind, const char *path)
    {
        s->db.records = static_cast<pkg_record *>(std::realloc(s->db.records, (s->db.count + 1) * sizeof(pkg_record)));
        pkg_record *r = &s->db.records[s->db.count++];

        std::memset(r, 0, sizeof(*r));
        r->kind                   = kind;
        r->manifest.files         = static_cast<pkg_file *>(std::calloc(1, sizeof(pkg_file)));
        r->manifest.file_count    = 1;
        r->manifest.file_capacity = 1;
        std::snprintf(r->manifest.files[0].path, sizeof(r->manifest.files[0].path), "%s", path);
    }

    static void write(const std::string &text) { std::ofstream(autoexec, std::ios::binary) << text; }

    static std::string read()
    {
        std::ifstream     in(autoexec, std::ios::binary);
        std::stringstream text;

        text << in.rdbuf();
        return text.str();
    }

    static bool exists() { return std::filesystem::exists(autoexec); }

    std::filesystem::path previous, directory;
    pkg_state            *s = nullptr;
};
}  // namespace

TEST_F(Autoexec, AppsLineAddedAndTakenOut)
{
    write("@ECHO OFF\r\nPROMPT $P$G");

    // A package of DOS64's own, outside \APPS\BIN, changes nothing.
    install(PKG_KIND_DOS64, "DOS64\\EDIT.EXE");
    EXPECT_EQ(pkg_apps_path(s), 0);
    EXPECT_EQ(read(), "@ECHO OFF\r\nPROMPT $P$G");

    // One with its executable in \APPS\BIN adds the line, after a line's end for the last line.
    install(PKG_KIND_DOS64, "APPS\\BIN\\7Z.EXE");
    EXPECT_EQ(pkg_apps_path(s), 1);
    EXPECT_EQ(read(), "@ECHO OFF\r\nPROMPT $P$G\r\nPATH %PATH%;C:\\APPS\\BIN\r\n");

    // Once there, it is not added again.
    EXPECT_EQ(pkg_apps_path(s), 0);

    // Removed, it takes the line out and keeps the rest.
    s->db.count = 1;
    EXPECT_EQ(pkg_apps_path(s), 2);
    EXPECT_EQ(read(), "@ECHO OFF\r\nPROMPT $P$G\r\n");
    s->db.count = 2;
}

TEST_F(Autoexec, AppsLineInAFileOfItsOwn)
{
    // Without AUTOEXEC.BAT, PKG makes it for the line, and deletes it when the line goes and leaves it empty.
    install(PKG_KIND_DOS64, "\\apps/bin/file.exe");
    EXPECT_EQ(pkg_apps_path(s), 1);
    EXPECT_EQ(read(), "PATH %PATH%;C:\\APPS\\BIN\r\n");

    s->db.count = 0;
    EXPECT_EQ(pkg_apps_path(s), 2);
    EXPECT_FALSE(exists());
    s->db.count = 1;
}

TEST_F(Autoexec, NotTheAppsDirectories)
{
    // \APPS\SHARE, \APPS\NAME and a directory whose name starts as BIN's do not put \APPS\BIN on the PATH.
    install(PKG_KIND_DOS64, "APPS\\SHARE\\MISC\\MAGIC.MGC");
    install(PKG_KIND_DOS64, "APPS\\7ZIP\\README.TXT");
    install(PKG_KIND_DOS64, "APPS\\BINARIES\\X.EXE");
    install(PKG_KIND_DOS64, "APPS");
    EXPECT_EQ(pkg_apps_path(s), 0);
    EXPECT_FALSE(exists());
}

TEST_F(Autoexec, TheUsersOwnLine)
{
    // The user's own line, SET's or in other case, counts as PKG's and is taken out with it.
    write("@ set path=%path%;c:\\apps\\bin  \r\nPATH %PATH%;C:\\FREEDOS\\BIN\r\n");
    install(PKG_KIND_DOS64, "APPS\\BIN\\7Z.EXE");
    EXPECT_EQ(pkg_apps_path(s), 0);

    s->db.count = 0;
    EXPECT_EQ(pkg_apps_path(s), 2);
    EXPECT_EQ(read(), "PATH %PATH%;C:\\FREEDOS\\BIN\r\n");
    s->db.count = 1;
}

TEST_F(Autoexec, FreedosAndAppsSideBySide)
{
    install(PKG_KIND_FREEDOS, "FREEDOS\\BIN\\DEBUG.COM");
    install(PKG_KIND_DOS64, "APPS\\BIN\\7Z.EXE");
    EXPECT_EQ(pkg_freedos_path(s), 1);
    EXPECT_EQ(pkg_apps_path(s), 1);
    EXPECT_EQ(read(), "PATH %PATH%;C:\\FREEDOS\\BIN\r\nPATH %PATH%;C:\\APPS\\BIN\r\n");

    // Removing the FreeDOS package takes its line out and keeps the other.
    std::swap(s->db.records[0], s->db.records[1]);
    s->db.count = 1;
    EXPECT_EQ(pkg_freedos_path(s), 2);
    EXPECT_EQ(pkg_apps_path(s), 0);
    EXPECT_EQ(read(), "PATH %PATH%;C:\\APPS\\BIN\r\n");
    s->db.count = 2;
}

TEST_F(Autoexec, FreedosFilesAreNotApps)
{
    // A FreeDOS package's files, which go in \FREEDOS, do not count as an additional program's.
    install(PKG_KIND_FREEDOS, "APPS\\BIN\\ODD.COM");
    EXPECT_EQ(pkg_apps_path(s), 0);
    EXPECT_FALSE(exists());
}