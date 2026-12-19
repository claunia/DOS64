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
 * @file apps_tests.cpp
 * @brief Unit tests for MAXVIEW's programs list and icon sets: ViewMAX's [Programs] lines, finding an application and
 *        a document's, configuring and removing, and each set's drawings.
 */

#include <cstring>
#include <set>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "apps.h"
#include "icons.h"

namespace
{

TEST(MaxviewApps, ParsesViewmaxLines)
{
    app a;

    ASSERT_TRUE(apps_parse("(p:10,42) EDITOR.EXE *.ME,*.TXT", &a));
    EXPECT_TRUE(a.parameters);
    EXPECT_STREQ(a.name, "EDITOR.EXE");
    EXPECT_EQ(a.app_icon, 10);
    EXPECT_EQ(a.doc_icon, APPS_GENERIC);  // ViewMAX's own numbers past MAXVIEW's sets are the generic ones.
    ASSERT_EQ(a.type_count, 2);
    EXPECT_STREQ(a.types[0], "ME");
    EXPECT_STREQ(a.types[1], "TXT");

    ASSERT_TRUE(apps_parse("(M:-1,40) PROG.COM ~\t\t# a comment", &a));
    EXPECT_FALSE(a.parameters);
    EXPECT_EQ(a.type_count, 0);

    EXPECT_FALSE(apps_parse("(D:-1,02) ~ *.*", &a));           // Folders.
    EXPECT_FALSE(apps_parse("(G:12,44) DRAW.APP *.GEM", &a));  // GEM's programs.
    EXPECT_FALSE(apps_parse("Path=A:\\*.*", &a));
}

TEST(MaxviewApps, FormatsWhatItParses)
{
    app  a, b;
    char line[300];

    ASSERT_TRUE(apps_parse("(P:15,15) EDIT.EXE *.TXT,*.INI", &a));
    apps_format(&a, line, sizeof(line));
    EXPECT_STREQ(line, "(P:15,15) EDIT.EXE *.TXT,*.INI");
    ASSERT_TRUE(apps_parse(line, &b));
    EXPECT_EQ(memcmp(&a, &b, sizeof(a)), 0);

    ASSERT_TRUE(apps_parse("(m:-1,-1) GO.BAT ~", &a));
    apps_format(&a, line, sizeof(line));
    EXPECT_STREQ(line, "(M:-1,-1) GO.BAT ~");
}

TEST(MaxviewApps, FindsApplicationsAndDocuments)
{
    app_list l;

    apps_defaults(&l);

    ASSERT_NE(apps_find(&l, "edit.exe", false), nullptr);
    EXPECT_EQ(apps_find(&l, "OTHER.EXE", false), nullptr);
    ASSERT_NE(apps_find(&l, "OTHER.EXE", true), nullptr);  // *.EXE.
    EXPECT_TRUE(apps_find(&l, "OTHER.EXE", true)->parameters);
    EXPECT_EQ(apps_find(&l, "README.TXT", true), nullptr);

    ASSERT_NE(apps_for_document(&l, "readme.txt"), nullptr);
    EXPECT_STREQ(apps_for_document(&l, "readme.txt")->name, "EDIT.EXE");
    EXPECT_EQ(apps_for_document(&l, "PICTURE.PCX"), nullptr);
    EXPECT_EQ(apps_for_document(&l, "NOTYPE"), nullptr);
}

TEST(MaxviewApps, TheLastConfiguredCounts)
{
    app_list l;
    app      a;

    apps_defaults(&l);
    int count = l.count;

    ASSERT_TRUE(apps_parse("(M:14,14) CALC.EXE *.TXT,*.WKS", &a));
    ASSERT_TRUE(apps_configure(&l, &a));
    EXPECT_EQ(l.count, count + 1);
    EXPECT_STREQ(apps_for_document(&l, "A.TXT")->name, "CALC.EXE");
    EXPECT_STREQ(apps_for_document(&l, "A.INI")->name, "EDIT.EXE");

    // Configured again, it replaces what it had.
    a.type_count = 1;
    ASSERT_TRUE(apps_configure(&l, &a));
    EXPECT_EQ(l.count, count + 1);
    EXPECT_EQ(apps_for_document(&l, "A.WKS"), nullptr);

    EXPECT_TRUE(apps_remove(&l, "calc.exe"));
    EXPECT_FALSE(apps_remove(&l, "CALC.EXE"));
    EXPECT_STREQ(apps_for_document(&l, "A.TXT")->name, "EDIT.EXE");

    // It holds so many.
    for(int i = 0; l.count < APPS_MAX; i++)
    {
        snprintf(a.name, sizeof(a.name), "P%d.EXE", i);
        ASSERT_TRUE(apps_configure(&l, &a));
    }

    snprintf(a.name, sizeof(a.name), "ONEMORE.EXE");
    EXPECT_FALSE(apps_configure(&l, &a));
}

TEST(MaxviewIcons, EachSetHasItsOwn)
{
    std::set<std::string> names, drawings;

    for(int set = 0; set < ICONS_SETS; set++)
    {
        names.insert(icons_name(set));

        for(int document = 0; document < 2; document++)
        {
            std::vector<uint8_t> pixels(32 * 24, GFX_LIGHT_GRAY);
            gfx_surface          g;

            gfx_init(&g, pixels.data(), 32, 32, 24);
            icons_draw(&g, set, document, 0, 0, false);
            drawings.insert(std::string(pixels.begin(), pixels.end()));
        }
    }

    EXPECT_EQ(names.size(), (size_t)ICONS_SETS);
    EXPECT_EQ(drawings.size(), (size_t)ICONS_SETS * 2);
    EXPECT_STREQ(icons_name(ICONS_GENERIC), "Generic");
    EXPECT_STREQ(icons_name(99), "Generic");
}

}  // namespace