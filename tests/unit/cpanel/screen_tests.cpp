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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file screen_tests.cpp
 * @brief Host tests of CPANEL's Screen category file logic.
 */

#include <cstdio>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

#include <dos64.h>

#include "../../../apps/cpanel/screen.h"

extern "C"
{
    const char *cp_strings[CP_STR_COUNT] = {};

    dos64_pib *dos64_get_pib(void) { return NULL; }

    void cpanel_set_object(sap_object *obj, int kind, int x, int y, int w, int h, const char *text, uintptr_t value,
                           int flags)
    {
        (void)obj;
        (void)kind;
        (void)x;
        (void)y;
        (void)w;
        (void)h;
        (void)text;
        (void)value;
        (void)flags;
    }
}

namespace
{
struct TempFiles
{
    char config[80], config_backup[80], autoexec[80], autoexec_backup[80];

    TempFiles()
    {
        static int counter = 0;
        int        id      = counter++;

        snprintf(config, sizeof(config), "/tmp/dos64-cpanel-screen-%d-%d-config.sys", (int)getpid(), id);
        snprintf(config_backup, sizeof(config_backup), "%s.bak", config);
        snprintf(autoexec, sizeof(autoexec), "/tmp/dos64-cpanel-screen-%d-%d-autoexec.bat", (int)getpid(), id);
        snprintf(autoexec_backup, sizeof(autoexec_backup), "%s.bak", autoexec);

        for(const char *path : {config, config_backup, autoexec, autoexec_backup}) std::remove(path);
    }

    ~TempFiles()
    {
        for(const char *path : {config, config_backup, autoexec, autoexec_backup}) std::remove(path);
    }

    static void write(const char *path, const std::string &content)
    {
        FILE *f = std::fopen(path, "wb");
        ASSERT_NE(f, nullptr);
        ASSERT_EQ(std::fwrite(content.data(), 1, content.size(), f), content.size());
        ASSERT_EQ(std::fclose(f), 0);
    }

    static std::string read(const char *path)
    {
        FILE *f = std::fopen(path, "rb");
        EXPECT_NE(f, nullptr);
        if(!f) return "";

        std::string out;
        char        buffer[512];
        size_t      size;

        while((size = std::fread(buffer, 1, sizeof(buffer), f)) > 0) out.append(buffer, size);

        std::fclose(f);
        return out;
    }

    bool open()
    { return cp_screen_open_paths(&screen_state, config, config_backup, autoexec, autoexec_backup, "C:\\DOS64"); }

    static bool exists(const char *path)
    {
        FILE *f = std::fopen(path, "rb");
        if(!f) return false;
        std::fclose(f);
        return true;
    }
};

class ScreenTest : public ::testing::Test
{
protected:
    TempFiles files;

    void SetUp() override { cp_screen_close(&screen_state); }

    void TearDown() override { cp_screen_close(&screen_state); }
};
}  // namespace

TEST_F(ScreenTest, QuantizedValuesAndUnchangedApplyLeaveFilesAlone)
{
    const std::string config   = "REM keep\r\nDEVICEHIGH=C:\\DOS64\\ANSI.SYS /X\r\n";
    const std::string autoexec = "@ECHO OFF\r\nMODE CON LINES=49\r\nPATH C:\\DOS64\r\n";

    files.write(files.config, config);
    files.write(files.autoexec, autoexec);
    ASSERT_TRUE(files.open());

    EXPECT_EQ(screen_state.lines, 43u);
    EXPECT_TRUE(screen_state.ansi);
    EXPECT_EQ(cp_screen_apply(nullptr, nullptr), 0);
    EXPECT_EQ(files.read(files.config), config);
    EXPECT_EQ(files.read(files.autoexec), autoexec);
    EXPECT_FALSE(files.exists(files.config_backup));
    EXPECT_FALSE(files.exists(files.autoexec_backup));
}

TEST_F(ScreenTest, EnableFiftyLinesAndAnsiWritesBothFilesAndBackups)
{
    const std::string config   = "REM keep\r\nFILES=40\r\n";
    const std::string autoexec = "@ECHO OFF\r\nMODE CON LINES=25\r\nPATH C:\\DOS64\r\n";

    files.write(files.config, config);
    files.write(files.autoexec, autoexec);
    ASSERT_TRUE(files.open());

    screen_state.lines = 50;
    screen_state.ansi  = true;
    ASSERT_EQ(cp_screen_apply(nullptr, nullptr), 0);

    EXPECT_EQ(files.read(files.config), "REM keep\r\nFILES=40\r\nDEVICE=C:\\DOS64\\ANSI.SYS\r\n");
    EXPECT_EQ(files.read(files.autoexec), "@ECHO OFF\r\nMODE CON LINES=50\r\nPATH C:\\DOS64\r\n");
    EXPECT_EQ(files.read(files.config_backup), config);
    EXPECT_EQ(files.read(files.autoexec_backup), autoexec);
}

TEST_F(ScreenTest, TwentyFiveLinesAndNoAnsiRemoveOnlyTheirOwnLines)
{
    const std::string config   = "REM keep\r\nDEVICE=C:\\DOS64\\ANSI.SYS\r\nFILES=40\r\n";
    const std::string autoexec = "ECHO OFF\r\nMODE CON LINES=50\r\nPATH C:\\DOS64\r\n";

    files.write(files.config, config);
    files.write(files.autoexec, autoexec);
    ASSERT_TRUE(files.open());

    screen_state.lines = 25;
    screen_state.ansi  = false;
    ASSERT_EQ(cp_screen_apply(nullptr, nullptr), 0);

    EXPECT_EQ(files.read(files.config), "REM keep\r\nFILES=40\r\n");
    EXPECT_EQ(files.read(files.autoexec), "@ECHO OFF\r\nPATH C:\\DOS64\r\n");
    EXPECT_EQ(files.read(files.config_backup), config);
    EXPECT_EQ(files.read(files.autoexec_backup), autoexec);
}