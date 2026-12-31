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
 * @brief CPANEL's Scale and resolution readers and byte-preserving writers (D409).
 */

#include <cstdio>
#include <cstdlib>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

#include "../../../apps/cpanel/settings.h"

namespace
{

struct TempIni
{
    char path[64];
    char backup[64];

    TempIni()
    {
        static int counter = 0;
        snprintf(path, sizeof(path), "/tmp/dos64-cpanel-settings-%d-%d.ini", (int)getpid(), counter++);
        snprintf(backup, sizeof(backup), "%s.bak", path);
        std::remove(path);
        std::remove(backup);
    }

    ~TempIni()
    {
        std::remove(path);
        std::remove(backup);
    }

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

TEST(CpanelSettings, ResolutionReadFollowsTheLoaderAndTheLastValidValueWins)
{
    const std::string ini = "; resolution=1920x1080\r\n"
                            "[any section]\r\n"
                            " ReSolUtIoN = 640X480 \t\r\n"
                            "resolution=800x600\r\n"
                            "resolution=not-a-size\r\n";
    char              value[32];

    ASSERT_TRUE(
        cp_settings_resolution_read(reinterpret_cast<const uint8_t *>(ini.data()), ini.size(), value, sizeof(value)));
    EXPECT_STREQ(value, "800x600");

    const std::string keep = "resolution=640x480\nReSolUtIoN = KeEp\n";
    ASSERT_TRUE(
        cp_settings_resolution_read(reinterpret_cast<const uint8_t *>(keep.data()), keep.size(), value, sizeof(value)));
    EXPECT_STREQ(value, "keep");

    const std::string invalid = "resolution=0x480\nresolution=640x\nresolution = \n";
    EXPECT_FALSE(cp_settings_resolution_read(reinterpret_cast<const uint8_t *>(invalid.data()), invalid.size(), value,
                                             sizeof(value)));
}

TEST(CpanelSettings, ResolutionReadCanonicalizesTheSize)
{
    const std::string ini = "resolution=00640X00480\n";
    char              value[32];

    ASSERT_TRUE(
        cp_settings_resolution_read(reinterpret_cast<const uint8_t *>(ini.data()), ini.size(), value, sizeof(value)));
    EXPECT_STREQ(value, "640x480");
}

TEST(CpanelSettings, ResolutionWriteDropsDuplicatesAndPreservesEveryOtherByte)
{
    const std::string ini  = "; keep this\r\n"
                             "[section]\r\n"
                             "resolution=640x480\r\n"
                             "log = serial\r\n"
                             " RESOLUTION = 800X600 \t\r\n"
                             "resolution=bad\r\n"
                             "runtime=off";
    size_t            size = 0;
    uint8_t          *out =
        cp_settings_resolution_write(reinterpret_cast<const uint8_t *>(ini.data()), ini.size(), "1920X1080", &size);

    ASSERT_NE(out, nullptr);
    EXPECT_EQ(std::string(reinterpret_cast<char *>(out), size), "; keep this\r\n"
                                                                "[section]\r\n"
                                                                "log = serial\r\n"
                                                                "runtime=off\r\n"
                                                                "resolution=1920x1080\r\n");
    std::free(out);
}

TEST(CpanelSettings, ResolutionWriteWithNoSizeRemovesTheKeyWithoutAddingKeep)
{
    const std::string ini  = "resolution=640x480\nlog=serial\nresolution=keep";
    size_t            size = 0;
    uint8_t          *out =
        cp_settings_resolution_write(reinterpret_cast<const uint8_t *>(ini.data()), ini.size(), nullptr, &size);

    ASSERT_NE(out, nullptr);
    EXPECT_EQ(std::string(reinterpret_cast<char *>(out), size), "log=serial\n");
    std::free(out);
}

TEST(CpanelSettings, ResolutionWriteCreatesAMissingFileAndRejectsAnInvalidSize)
{
    size_t   size = 99;
    uint8_t *out  = cp_settings_resolution_write(nullptr, 0, "640x480", &size);

    ASSERT_NE(out, nullptr);
    EXPECT_EQ(std::string(reinterpret_cast<char *>(out), size), "resolution=640x480\r\n");
    std::free(out);

    out = cp_settings_resolution_write(nullptr, 0, "keep", &size);
    EXPECT_EQ(out, nullptr);
    EXPECT_EQ(size, 0);
}

TEST(CpanelSettings, TextWriteLeavesAnUnchangedFileAndItsBackupAlone)
{
    TempIni           ini;
    cp_text_file      file     = {};
    const std::string original = "REM keep\r\nFILES=40\r\n";

    ini.write(original);
    ASSERT_TRUE(cp_settings_text_open(&file, ini.path, ini.backup));
    EXPECT_FALSE(cp_settings_text_changed(&file));
    EXPECT_TRUE(cp_settings_text_write(&file));
    EXPECT_EQ(ini.read(), original);

    FILE *backup = std::fopen(ini.backup, "rb");
    EXPECT_EQ(backup, nullptr);
    if(backup) std::fclose(backup);

    cp_settings_text_close(&file);
}

TEST(CpanelSettings, TextWritePreservesOtherLinesAndBacksUpTheOriginal)
{
    TempIni           ini;
    cp_text_file      file     = {};
    const std::string original = "REM keep\r\nFILES=40\r\n";

    ini.write(original);
    ASSERT_TRUE(cp_settings_text_open(&file, ini.path, ini.backup));
    ASSERT_TRUE(config_set_directive(&file.text, "FILES", "200"));
    EXPECT_TRUE(cp_settings_text_write(&file));
    EXPECT_EQ(ini.read(), "REM keep\r\nFILES=200\r\n");

    FILE *f = std::fopen(ini.backup, "rb");
    ASSERT_NE(f, nullptr);
    char   buffer[64] = {};
    size_t size       = std::fread(buffer, 1, sizeof(buffer), f);
    std::fclose(f);
    EXPECT_EQ(std::string(buffer, size), original);

    cp_settings_text_close(&file);
}

/* A line added after Sapphire's, when that was the last, goes before it: Sapphire runs until it is left. */
TEST(CpanelSettings, ALineAddedAfterSapphireGoesBeforeIt)
{
    cp_text_file      file = {};
    const std::string text = "@ECHO OFF\r\nPATH C:\\DOS64\r\nSAPPHIRE\r\n";

    ASSERT_TRUE(config_text_read(&file.original, text.data(), text.size()));
    ASSERT_TRUE(config_text_read(&file.text, text.data(), text.size()));
    ASSERT_TRUE(config_set_command(&file.text, "NTP", "NTP /Q"));

    cp_settings_keep_sapphire_last(&file);

    ASSERT_EQ(file.text.count, 4u);
    EXPECT_STREQ(file.text.lines[2], "NTP /Q");
    EXPECT_STREQ(file.text.lines[3], "SAPPHIRE");

    cp_settings_text_close(&file);
}

/* A line the user keeps after Sapphire's, to run once it is left, stays there. */
TEST(CpanelSettings, ALineTheUserKeepsAfterSapphireStays)
{
    cp_text_file      file = {};
    const std::string text = "SAPPHIRE\r\nECHO Bye\r\n";

    ASSERT_TRUE(config_text_read(&file.original, text.data(), text.size()));
    ASSERT_TRUE(config_text_read(&file.text, text.data(), text.size()));
    ASSERT_TRUE(config_set_command(&file.text, "NTP", "NTP /Q"));

    cp_settings_keep_sapphire_last(&file);

    EXPECT_STREQ(file.text.lines[0], "SAPPHIRE");

    cp_settings_text_close(&file);
}

TEST(CpanelSettings, AutoexecWriteNormalizesEchoOff)
{
    TempIni      ini;
    cp_text_file file = {};

    ini.write("ECHO OFF\r\nKEYB GR,850\r\nPATH C:\\DOS64\r\n");
    ASSERT_TRUE(cp_settings_text_open(&file, ini.path, ini.backup));
    config_remove_command(&file.text, "KEYB");
    EXPECT_TRUE(cp_settings_autoexec_echo_off(&file));
    EXPECT_TRUE(cp_settings_text_write(&file));
    EXPECT_EQ(ini.read(), "@ECHO OFF\r\nPATH C:\\DOS64\r\n");

    cp_settings_text_close(&file);
}

}  // namespace