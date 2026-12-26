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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file settings_tests.cpp
 * @brief CPANEL's SAPPHIRE.INI Scale reader and byte-preserving writer against temporary files (D409).
 */

#include <cstdio>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

#include "../../../apps/cpanel/settings.h"

namespace
{

struct TempIni
{
    char path[64];

    TempIni()
    {
        static int counter = 0;
        snprintf(path, sizeof(path), "/tmp/dos64-cpanel-settings-%d-%d.ini", (int)getpid(), counter++);
        std::remove(path);
    }

    ~TempIni() { std::remove(path); }

    void write(const std::string &content)
    {
        FILE *f = std::fopen(path, "wb");
        ASSERT_NE(f, nullptr);
        ASSERT_EQ(std::fwrite(content.data(), 1, content.size(), f), content.size());
        ASSERT_EQ(std::fclose(f), 0);
    }

    std::string read()
    {
        FILE *f = std::fopen(path, "rb");
        EXPECT_NE(f, nullptr);
        if(!f) return "";

        std::string out;
        char        buf[512];
        size_t      n;

        while((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);

        std::fclose(f);
        return out;
    }
};

TEST(CpanelSettings, MissingFileIsAutomaticAndWriteCreatesIt)
{
    TempIni ini;

    EXPECT_EQ(cp_settings_scale_read(ini.path), 0);
    ASSERT_TRUE(cp_settings_scale_write(ini.path, 2));
    EXPECT_EQ(ini.read(), "Scale=2\r\n");
    EXPECT_EQ(cp_settings_scale_read(ini.path), 2);
}

TEST(CpanelSettings, ReadUsesSapphireExactKeyAndValueSemantics)
{
    TempIni ini;

    ini.write("Scale=1\r\n"
              "scale=2\r\n"
              "SCALE=3\r\n"
              "Scale =4\r\n"
              " Scale=5\t\r\n"
              "scale=   \r\n"
              "sCaLe=9\r\n"
              "Scale=2junk\r\n");
    EXPECT_EQ(cp_settings_scale_read(ini.path), 2);

    ini.write("Scale=junk\r\n");
    EXPECT_EQ(cp_settings_scale_read(ini.path), 0);

    ini.write("Scale=-3\r\n");
    EXPECT_EQ(cp_settings_scale_read(ini.path), -3);

    ini.write("Scale=8\r\n");
    EXPECT_EQ(cp_settings_scale_read(ini.path), 8);

    ini.write("Scale=2\r\nscale=\r\n");
    EXPECT_EQ(cp_settings_scale_read(ini.path), 2);
}

TEST(CpanelSettings, WriteNormalizesDuplicatesAndPreservesEveryOtherByte)
{
    TempIni ini;

    ini.write("; comment\r\n"
              "Directory=C:\\DOS64\\SAPPHIRE\r\n"
              "Scale=1\r\n"
              "Theme=FreeGEM\r\n"
              "Theme.Text=FF0000\r\n"
              "scale=2\r\n"
              "SCALE=9\r\n"
              "Scale =8\r\n"
              "Custom=keep\r\n");

    ASSERT_TRUE(cp_settings_scale_write(ini.path, 3));
    EXPECT_EQ(ini.read(), "; comment\r\n"
                          "Directory=C:\\DOS64\\SAPPHIRE\r\n"
                          "Theme=FreeGEM\r\n"
                          "Theme.Text=FF0000\r\n"
                          "SCALE=9\r\n"
                          "Scale =8\r\n"
                          "Custom=keep\r\n"
                          "Scale=3\r\n");
    EXPECT_EQ(cp_settings_scale_read(ini.path), 3);
}

TEST(CpanelSettings, WriteKeepsLfAndSuppliesAMissingFinalNewline)
{
    TempIni ini;

    ini.write("Directory=C:\\DOS64\\SAPPHIRE\nScale=1\nTheme=Default");
    ASSERT_TRUE(cp_settings_scale_write(ini.path, 4));
    EXPECT_EQ(ini.read(), "Directory=C:\\DOS64\\SAPPHIRE\nTheme=Default\nScale=4\n");
}

TEST(CpanelSettings, WriteKeepsCrlfAndSuppliesAMissingFinalNewline)
{
    TempIni ini;

    ini.write("Scale=1\r\nDirectory=C:\\DOS64\\SAPPHIRE");
    ASSERT_TRUE(cp_settings_scale_write(ini.path, 2));
    EXPECT_EQ(ini.read(), "Directory=C:\\DOS64\\SAPPHIRE\r\nScale=2\r\n");
}

TEST(CpanelSettings, WriteRemovesEmptyAndDuplicateKeys)
{
    TempIni ini;

    ini.write("Scale=\r\nscale=2\r\nScale=\r\n");
    ASSERT_TRUE(cp_settings_scale_write(ini.path, 1));
    EXPECT_EQ(ini.read(), "Scale=1\r\n");
}

TEST(CpanelSettings, WriteDropsAWholeLongLineWhenItsContinuationIsAKey)
{
    TempIni     ini;
    std::string content(511, 'A');

    content += "Scale=9\r\nDirectory=X\r\nscale=2\r\n";
    ini.write(content);
    ASSERT_EQ(cp_settings_scale_read(ini.path), 2);

    ASSERT_TRUE(cp_settings_scale_write(ini.path, 3));
    EXPECT_EQ(ini.read(), "Directory=X\r\nScale=3\r\n");
    EXPECT_EQ(cp_settings_scale_read(ini.path), 3);
}

}  // namespace