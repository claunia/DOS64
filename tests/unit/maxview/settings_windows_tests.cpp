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
 * @file settings_windows_tests.cpp
 * @brief Unit tests for MAXVIEW.INI's windows list (D253): any number of [WindowN] sections, in ViewMAX's
 *        layout, read and written back.
 */

#include <cstring>
#include <string>

#include <gtest/gtest.h>

#include "settings.h"

/* items.c's wildcard match is not exercised here; the linker only needs it to exist. */
extern "C" bool fs_wildcard_match(const char *pattern, const char *name)
{
    (void)pattern; (void)name;
    return false;
}

namespace
{

TEST(MaxviewSettingsWindows, ReadsAnyNumberOfWindowSections)
{
    const char ini[] = "[Prefs]\r\n"
                       "ConfirmDeletes=1\r\n"
                       "\r\n"
                       "[Window1]\r\n"
                       "Tree=1\r\n"
                       "View=1\r\n"
                       "Sort=1\r\n"
                       "Path=C:\\DOS64\\*.EXE\r\n"
                       "Wildcards=*.EXE\r\n"
                       "\r\n"
                       "[Window2]\r\n"
                       "Path=~\r\n"
                       "Full=1\r\n"
                       "\r\n"
                       "[Window3]\r\n"
                       "Tree=0\r\n"
                       "View=2\r\n"
                       "Sort=3\r\n"
                       "Path=D:\\WORK\\*.*\r\n"
                       "Wildcards=*.*\r\n";

    settings s{};

    settings_read(ini, sizeof(ini) - 1, &s);

    ASSERT_TRUE(s.have_windows);
    EXPECT_EQ(s.nwindows, 3);

    EXPECT_TRUE(s.windows[0].split);
    EXPECT_TRUE(s.windows[0].text);
    EXPECT_EQ(s.windows[0].order, ORDER_DATE);
    EXPECT_STREQ(s.windows[0].path, "C:\\DOS64");
    EXPECT_STREQ(s.windows[0].wildcard, "*.EXE");
    EXPECT_FALSE(s.windows[0].drives);
    EXPECT_FALSE(s.windows[0].full);

    EXPECT_TRUE(s.windows[1].drives);
    EXPECT_TRUE(s.windows[1].full);
    EXPECT_STREQ(s.windows[1].wildcard, "*.*");  // not given: the default

    EXPECT_FALSE(s.windows[2].split);
    EXPECT_FALSE(s.windows[2].text);
    EXPECT_EQ(s.windows[2].order, ORDER_TYPE);
    EXPECT_STREQ(s.windows[2].path, "D:\\WORK");
    EXPECT_STREQ(s.windows[2].wildcard, "*.*");
}

TEST(MaxviewSettingsWindows, ReadsMultiDigitSectionsAndIgnoresOutOfRangeOnes)
{
    const char ini[] = "[Window1]\r\n"
                       "Path=C:\\*.*\r\n"
                       "\r\n"
                       "[Window10]\r\n"
                       "Path=D:\\*.*\r\n"
                       "\r\n"
                       "[Window99]\r\n"  // beyond VIEW_MAX_WINDOWS: ignored
                       "Path=E:\\*.*\r\n";

    settings s{};

    settings_read(ini, sizeof(ini) - 1, &s);

    ASSERT_TRUE(s.have_windows);
    EXPECT_EQ(s.nwindows, 10);
    EXPECT_STREQ(s.windows[0].path, "C:\\");
    EXPECT_STREQ(s.windows[9].path, "D:\\");
}

TEST(MaxviewSettingsWindows, LegacyTwoWindowFileReadsAsTwo)
{
    const char ini[] = "[Window1]\r\n"
                       "Path=C:\\DOS64\\*.*\r\n"
                       "\r\n"
                       "[Window2]\r\n"
                       "Path=~\r\n";

    settings s{};

    settings_read(ini, sizeof(ini) - 1, &s);

    ASSERT_TRUE(s.have_windows);
    EXPECT_EQ(s.nwindows, 2);
}

TEST(MaxviewSettingsWindows, WritesEveryWindowAndReadsItBack)
{
    settings s{};

    s.prefs         = {true, true, true, false, true, 3};
    s.have_windows  = true;
    s.nwindows      = 3;
    s.windows[0]    = {false, true, false, false, ORDER_SIZE, "C:\\", "*.TXT"};
    s.windows[1]    = {true, false, true, true, ORDER_TYPE, "", "*.*"};
    s.windows[2]    = {false, false, false, false, ORDER_NAME, "D:\\WORK", "*.*"};

    static char text[65536];
    size_t      length = settings_write(&s, text, sizeof(text));

    ASSERT_GT(length, 0u);

    std::string out(text, length);

    EXPECT_NE(out.find("[Window1]\r\n"), std::string::npos);
    EXPECT_NE(out.find("[Window2]\r\n"), std::string::npos);
    EXPECT_NE(out.find("[Window3]\r\n"), std::string::npos);
    EXPECT_EQ(out.find("[Window4]"), std::string::npos);
    EXPECT_NE(out.find("Path=~\r\n"), std::string::npos);  // the drives' window

    settings r{};

    settings_read(text, length, &r);

    ASSERT_TRUE(r.have_windows);
    ASSERT_EQ(r.nwindows, 3);

    for(int i = 0; i < 3; i++)
    {
        EXPECT_EQ(r.windows[i].drives, s.windows[i].drives) << i;
        EXPECT_EQ(r.windows[i].split, s.windows[i].split) << i;
        EXPECT_EQ(r.windows[i].text, s.windows[i].text) << i;
        EXPECT_EQ(r.windows[i].full, s.windows[i].full) << i;
        EXPECT_EQ(r.windows[i].order, s.windows[i].order) << i;
        EXPECT_STREQ(r.windows[i].path, s.windows[i].path) << i;
        EXPECT_STREQ(r.windows[i].wildcard, s.windows[i].wildcard) << i;
    }
}

TEST(MaxviewSettingsWindows, NoWindowSectionsMeansNoWindowsWritten)
{
    const char ini[] = "[Prefs]\r\nConfirmDeletes=1\r\n";

    settings s{};

    settings_read(ini, sizeof(ini) - 1, &s);

    EXPECT_FALSE(s.have_windows);
    EXPECT_EQ(s.nwindows, 0);

    static char text[65536];
    size_t      length = settings_write(&s, text, sizeof(text));

    ASSERT_GT(length, 0u);
    EXPECT_EQ(std::string(text, length).find("[Window"), std::string::npos);
}

}  // namespace
