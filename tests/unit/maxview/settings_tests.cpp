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
 * @file settings_tests.cpp
 * @brief Unit tests for MAXVIEW.INI: reading ViewMAX's layout, with its comments and tabs, and writing what it reads.
 */

#include <cstring>
#include <string>

#include <gtest/gtest.h>

#include "settings.h"

namespace
{

const char ini[] = "[Prefs]\r\n"
                   "ConfirmDeletes=0\t\t# 1 => yes, 0 => no\r\n"
                   "ClicksSpeed=4\r\n"
                   "MenuKind=1\r\n"
                   "AutoSave=1\r\n"
                   "\r\n"
                   "[Window1]\r\n"
                   "Sliders=0,0\t\t# not MAXVIEW's\r\n"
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
                   "# Programs: (a:b,c) d [e]\r\n"
                   "[Programs]\r\n"
                   "(D:-1,02) ~ *.*\r\n"
                   "(P:08,-1) *.EXE ~\r\n"
                   "(m:15,15) WRITE.EXE *.WRI,*.DOC\t\r\n"
                   "\r\n"
                   "[Colors]\r\n"
                   "MaxColors=2\r\n"
                   "CurrentColor=1\r\n"
                   "ColorSet0=\"Plain\"\r\n"
                   "\t\tName=\t\t1,0,\t2,5\r\n"
                   "ColorSet1=\"Mine\"\r\n"
                   "\t\tDesktop=\t2,6,\t2,1\r\n"
                   "\t\tButton=\t3,0,\t1,0\r\n";

struct Settings : ::testing::Test
{
    app_list    apps;
    scheme_list schemes;
    settings    s{};

    void SetUp() override
    {
        apps_defaults(&apps);
        schemes_defaults(&schemes);
        s.prefs   = {true, true, true, false, true, 3};
        s.apps    = &apps;
        s.schemes = &schemes;
    }
};

TEST_F(Settings, ReadsViewmaxLayout)
{
    settings_read(ini, sizeof(ini) - 1, &s);

    EXPECT_FALSE(s.prefs.confirm_deletes);
    EXPECT_TRUE(s.prefs.confirm_copies);  // Not given: kept.
    EXPECT_EQ(s.prefs.double_click, 5);
    EXPECT_TRUE(s.click_menus);
    EXPECT_TRUE(s.prefs.save_on_exit);

    ASSERT_TRUE(s.have_windows);
    EXPECT_TRUE(s.windows[0].split);
    EXPECT_TRUE(s.windows[0].text);
    EXPECT_EQ(s.windows[0].order, ORDER_DATE);
    EXPECT_STREQ(s.windows[0].path, "C:\\DOS64");
    EXPECT_STREQ(s.windows[0].wildcard, "*.EXE");
    EXPECT_TRUE(s.windows[1].drives);
    EXPECT_TRUE(s.windows[1].full);
    EXPECT_STREQ(s.windows[1].wildcard, "*.*");

    // The programs: the folders' line left out.
    ASSERT_EQ(apps.count, 2);
    EXPECT_STREQ(apps.list[0].name, "*.EXE");
    EXPECT_STREQ(apps.list[1].name, "WRITE.EXE");
    EXPECT_FALSE(apps.list[1].parameters);
    EXPECT_EQ(apps.list[1].type_count, 2);

    // The colour sets: what a set does not give is Color's.
    ASSERT_EQ(schemes.count, 2);
    EXPECT_EQ(schemes.current, 1);
    EXPECT_STREQ(schemes.sets[0].name, "Plain");
    EXPECT_EQ(schemes.sets[0].title.foreground, 1);
    EXPECT_EQ(schemes.sets[0].title.style, 5);
    EXPECT_EQ(schemes.sets[1].desktop.foreground, 2);
    EXPECT_EQ(schemes.sets[1].desktop.style, 1);
    EXPECT_EQ(schemes.sets[1].face.interior, SCHEME_SOLID);
    EXPECT_EQ(schemes.sets[1].info.foreground, 8);
}

TEST_F(Settings, RootPathsKeepTheirBackslash)
{
    const char text[] = "[Window1]\nPath=A:\\*.*\n";

    settings_read(text, sizeof(text) - 1, &s);
    EXPECT_STREQ(s.windows[0].path, "A:\\");
    EXPECT_FALSE(s.windows[0].drives);
}

TEST_F(Settings, ReadsWhatItWrites)
{
    s.prefs.confirm_copies = false;
    s.prefs.double_click   = 1;
    s.click_menus          = true;
    s.have_windows         = true;
    s.windows[0]           = {false, true, false, false, ORDER_SIZE, "C:\\", "*.TXT"};
    s.windows[1]           = {true, false, true, true, ORDER_TYPE, "", "*.*"};
    schemes.current        = 6;

    app a;

    ASSERT_TRUE(apps_parse("(M:3,3) PAINT.EXE *.PCX", &a));
    ASSERT_TRUE(apps_configure(&apps, &a));

    static char text[65536];
    size_t      length = settings_write(&s, text, sizeof(text));

    ASSERT_GT(length, 0u);
    EXPECT_NE(std::string(text, length).find("Path=C:\\*.TXT\r\n"), std::string::npos);

    app_list    apps2;
    scheme_list schemes2;
    settings    r{};

    apps2.count    = 0;
    schemes2.count = 0;
    r.apps         = &apps2;
    r.schemes      = &schemes2;
    settings_read(text, length, &r);

    EXPECT_EQ(r.prefs.confirm_deletes, s.prefs.confirm_deletes);
    EXPECT_EQ(r.prefs.confirm_copies, s.prefs.confirm_copies);
    EXPECT_EQ(r.prefs.confirm_overwrites, s.prefs.confirm_overwrites);
    EXPECT_EQ(r.prefs.save_on_exit, s.prefs.save_on_exit);
    EXPECT_EQ(r.prefs.sound, s.prefs.sound);
    EXPECT_EQ(r.prefs.double_click, s.prefs.double_click);
    EXPECT_TRUE(r.click_menus);
    ASSERT_TRUE(r.have_windows);

    for(int i = 0; i < 2; i++)
    {
        EXPECT_EQ(r.windows[i].drives, s.windows[i].drives) << i;
        EXPECT_EQ(r.windows[i].split, s.windows[i].split) << i;
        EXPECT_EQ(r.windows[i].text, s.windows[i].text) << i;
        EXPECT_EQ(r.windows[i].full, s.windows[i].full) << i;
        EXPECT_EQ(r.windows[i].order, s.windows[i].order) << i;
        EXPECT_STREQ(r.windows[i].path, s.windows[i].path) << i;
        EXPECT_STREQ(r.windows[i].wildcard, s.windows[i].wildcard) << i;
    }

    ASSERT_EQ(apps2.count, apps.count);
    EXPECT_EQ(memcmp(apps2.list, apps.list, sizeof(app) * (size_t)apps.count), 0);
    ASSERT_EQ(schemes2.count, schemes.count);
    EXPECT_EQ(schemes2.current, 6);
    EXPECT_EQ(memcmp(schemes2.sets, schemes.sets, sizeof(scheme) * (size_t)schemes.count), 0);

    EXPECT_EQ(settings_write(&s, text, 100), 0u);
}

}  // namespace