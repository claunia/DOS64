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
 * @file edit_tests.cpp
 * @brief CONFIGURE's edits of CONFIG.SYS and AUTOEXEC.BAT: directives and commands set, added and removed, every
 * other line kept.
 */

#include <gtest/gtest.h>
#include <cstdlib>
#include <string>

#include "edit.h"

namespace
{

/** The text after @p edit is applied to @p before. */
template <typename Edit>
std::string edited(const std::string &before, Edit edit)
{
    config_text text;
    size_t      length;

    EXPECT_TRUE(config_text_read(&text, before.data(), before.size()));
    edit(text);

    char       *out = config_text_write(&text, &length);
    std::string after(out, length);

    free(out);
    config_text_free(&text);
    return after;
}

}  // namespace

TEST(ConfigureEdit, ReplacesADirectiveKeepingTheOtherLines)
{
    std::string before = "REM settings\r\nCOUNTRY=001,437\r\nDEVICE=C:\\DOS64\\VIRTIO.SYS\r\n";

    EXPECT_EQ(edited(before, [](config_text &t) { config_set_directive(&t, "COUNTRY", "049,850"); }),
              "REM settings\r\nCOUNTRY=049,850\r\nDEVICE=C:\\DOS64\\VIRTIO.SYS\r\n");
}

TEST(ConfigureEdit, FindsDirectivesHoweverTheyAreWritten)
{
    config_text text;
    std::string before = "  country ?= 044 \r\nTz=Europe/Madrid\r\n";
    char        value[64];

    ASSERT_TRUE(config_text_read(&text, before.data(), before.size()));
    EXPECT_EQ(config_find_directive(&text, "COUNTRY"), 0);
    EXPECT_TRUE(config_directive_value(&text, "COUNTRY", value, sizeof(value)));
    EXPECT_STREQ(value, "044");
    EXPECT_TRUE(config_directive_value(&text, "TZ", value, sizeof(value)));
    EXPECT_STREQ(value, "Europe/Madrid");
    EXPECT_FALSE(config_directive_value(&text, "RTC", value, sizeof(value)));
    // A longer name is another directive.
    EXPECT_EQ(config_find_directive(&text, "COUNT"), -1);
    config_text_free(&text);
}

TEST(ConfigureEdit, AddsANewDirectiveAtTheCommonPartsEnd)
{
    // Lines before the first block are common; the new one goes after them, and blank lines stay where they were.
    std::string before = "FILES=40\r\n\r\n[NETWORK]\r\nDEVICE=C:\\DOS64\\VIRTIO.SYS\r\n";

    EXPECT_EQ(edited(before, [](config_text &t) { config_set_directive(&t, "TZ", "Europe/Lisbon"); }),
              "FILES=40\r\nTZ=Europe/Lisbon\r\n\r\n[NETWORK]\r\nDEVICE=C:\\DOS64\\VIRTIO.SYS\r\n");
}

TEST(ConfigureEdit, UsesTheCommonBlocksAndLeavesOtherBlocksAlone)
{
    std::string before = "[MENU]\r\nMENUITEM=A\r\n[A]\r\nRTC=LOCAL\r\n[COMMON]\r\nFILES=40\r\n";

    // [A]'s RTC is not the common part's: a common one is added, to [COMMON].
    EXPECT_EQ(edited(before, [](config_text &t) { config_set_directive(&t, "RTC", "UTC"); }),
              "[MENU]\r\nMENUITEM=A\r\n[A]\r\nRTC=LOCAL\r\n[COMMON]\r\nFILES=40\r\nRTC=UTC\r\n");
}

TEST(ConfigureEdit, RemovesEveryCommonLineOfADirective)
{
    std::string before = "TZ=UTC\r\nFILES=40\r\ntz = Europe/Madrid\r\n";

    EXPECT_EQ(edited(before, [](config_text &t) { config_remove_directive(&t, "TZ"); }), "FILES=40\r\n");
}

TEST(ConfigureEdit, KeepsLfLineEndsAndStopsAtCtrlZ)
{
    std::string before = "FILES=40\nBUFFERS=20\n\x1agarbage";

    EXPECT_EQ(edited(before, [](config_text &t) { config_set_directive(&t, "TZ", "UTC"); }),
              "FILES=40\nBUFFERS=20\nTZ=UTC\n");
    EXPECT_EQ(edited("", [](config_text &t) { config_set_directive(&t, "TZ", "UTC"); }), "TZ=UTC\r\n");
}

TEST(ConfigureEdit, FindsCommandsByTheirProgramHoweverWritten)
{
    config_text text;
    std::string before = "@ECHO OFF\r\nPATH C:\\DOS64\r\nLH C:\\DOS64\\keyb.exe GR,,KEYBOARD.SYS\r\n"
                         "NTP /R:60\r\nKEYBD /N1\r\n";

    ASSERT_TRUE(config_text_read(&text, before.data(), before.size()));
    EXPECT_EQ(config_find_command(&text, "KEYB"), 2);
    EXPECT_EQ(config_find_command(&text, "NTP"), 3);
    EXPECT_EQ(config_find_command(&text, "KEYBD"), 4);
    EXPECT_EQ(config_find_command(&text, "MIXER"), -1);
    config_text_free(&text);
}

TEST(ConfigureEdit, SetsAddsAndRemovesCommands)
{
    std::string before = "@ECHO OFF\r\nKEYB US\r\nPROMPT $P$G\r\n";

    EXPECT_EQ(edited(before, [](config_text &t) { config_set_command(&t, "KEYB", "KEYB GR"); }),
              "@ECHO OFF\r\nKEYB GR\r\nPROMPT $P$G\r\n");
    EXPECT_EQ(edited(before, [](config_text &t) { config_set_command(&t, "NTP", "NTP /R"); }),
              "@ECHO OFF\r\nKEYB US\r\nPROMPT $P$G\r\nNTP /R\r\n");
    EXPECT_EQ(edited(before, [](config_text &t) { config_remove_command(&t, "KEYB"); }),
              "@ECHO OFF\r\nPROMPT $P$G\r\n");
}