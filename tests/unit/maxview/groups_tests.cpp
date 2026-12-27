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
 * @file groups_tests.cpp
 * @brief Host tests of MAXVIEW's program groups (apps/maxview/groups.c): the first-start groups, the
 *        lookup, and the [GroupN] keys of MAXVIEW.INI.
 */

#include <gtest/gtest.h>

#include "groups.h"
#include "mvstrings.h"

namespace
{

/** Points the strings groups.c reads at their texts, as mv_strings_load() does in the program. */
struct Groups : ::testing::Test
{
    void SetUp() override
    {
        mv_strings[MV_STR_GROUP_MAIN]          = "Main";
        mv_strings[MV_STR_GROUP_ACCESSORIES]   = "Accessories";
        mv_strings[MV_STR_CONTROL_PANEL]       = "Control Panel";
        mv_strings[MV_STR_SHORTCUT_CALCULATOR] = "Calculator";
        mv_strings[MV_STR_SHORTCUT_CLOCK]      = "Clock";
    }
};

TEST_F(Groups, FirstStartHasMainAndAccessories)
{
    group_list l;

    groups_defaults(&l);

    ASSERT_EQ(l.count, 2);
    EXPECT_STREQ(l.list[0].name, "Main");
    ASSERT_EQ(l.list[0].count, 1);
    EXPECT_STREQ(l.list[0].shortcut[0].label, "Control Panel");
    EXPECT_STREQ(l.list[0].shortcut[0].command, "C:\\DOS64\\SAPPHIRE\\CPANEL.APP");

    EXPECT_STREQ(l.list[1].name, "Accessories");
    ASSERT_EQ(l.list[1].count, 2);
    EXPECT_STREQ(l.list[1].shortcut[0].label, "Calculator");
    EXPECT_STREQ(l.list[1].shortcut[0].command, "C:\\DOS64\\SAPPHIRE\\CALC.ACC");
    EXPECT_STREQ(l.list[1].shortcut[1].label, "Clock");
    EXPECT_STREQ(l.list[1].shortcut[1].command, "C:\\DOS64\\SAPPHIRE\\CLOCK.ACC");
}

TEST_F(Groups, FindsAGroupByNameAnyCase)
{
    group_list l;

    groups_defaults(&l);

    EXPECT_EQ(groups_find(&l, "Main"), &l.list[0]);
    EXPECT_EQ(groups_find(&l, "accessories"), &l.list[1]);
    EXPECT_EQ(groups_find(&l, "Games"), nullptr);
}

TEST_F(Groups, AddsShortcutsUpToTheLimit)
{
    group g{};

    EXPECT_TRUE(groups_add_shortcut(&g, "One", "C:\\ONE.EXE"));
    EXPECT_EQ(g.count, 1);
    EXPECT_STREQ(g.shortcut[0].label, "One");
    EXPECT_STREQ(g.shortcut[0].command, "C:\\ONE.EXE");

    g.count = GROUP_SHORTCUTS;
    EXPECT_FALSE(groups_add_shortcut(&g, "Full", "C:\\FULL.EXE"));
}

TEST_F(Groups, ParsesGroupSectionKeys)
{
    group_list l{};

    EXPECT_TRUE(groups_parse_key(&l, "Group1", "Name", "Main"));
    EXPECT_TRUE(groups_parse_key(&l, "Group1", "Shortcut1", "Control Panel|C:\\DOS64\\SAPPHIRE\\CPANEL.APP"));
    EXPECT_TRUE(groups_parse_key(&l, "Group2", "Name", "Accessories"));
    EXPECT_TRUE(groups_parse_key(&l, "Group2", "Shortcut1", "Calculator|C:\\DOS64\\SAPPHIRE\\CALC.ACC"));
    EXPECT_TRUE(groups_parse_key(&l, "Group2", "Shortcut2", "Clock|C:\\DOS64\\SAPPHIRE\\CLOCK.ACC"));

    ASSERT_EQ(l.count, 2);
    EXPECT_STREQ(l.list[0].name, "Main");
    ASSERT_EQ(l.list[0].count, 1);
    EXPECT_STREQ(l.list[0].shortcut[0].label, "Control Panel");
    EXPECT_STREQ(l.list[0].shortcut[0].command, "C:\\DOS64\\SAPPHIRE\\CPANEL.APP");
    EXPECT_STREQ(l.list[1].name, "Accessories");
    ASSERT_EQ(l.list[1].count, 2);
    EXPECT_STREQ(l.list[1].shortcut[1].label, "Clock");
}

TEST_F(Groups, GrowsTheListToTheSectionNumber)
{
    group_list l{};

    EXPECT_TRUE(groups_parse_key(&l, "Group3", "Name", "Games"));

    ASSERT_EQ(l.count, 3);
    EXPECT_STREQ(l.list[2].name, "Games");
    EXPECT_EQ(l.list[0].name[0], '\0');
}

TEST_F(Groups, RejectsKeysThatAreNotTheirs)
{
    group_list l{};

    EXPECT_FALSE(groups_parse_key(&l, "Window1", "Name", "Main"));
    EXPECT_FALSE(groups_parse_key(&l, "Group", "Name", "Main"));
    EXPECT_FALSE(groups_parse_key(&l, "Group0", "Name", "Main"));
    EXPECT_FALSE(groups_parse_key(&l, "Group17", "Name", "Main"));
    EXPECT_FALSE(groups_parse_key(&l, "Group1", "Path", "C:\\DOS64"));
    EXPECT_FALSE(groups_parse_key(&l, "Group1", "Shortcut", "Label|C:\\X.EXE"));
    EXPECT_FALSE(groups_parse_key(&l, "Group1", "Shortcut1", "NoCommand"));
    EXPECT_FALSE(groups_parse_key(&l, "Group1", "Shortcut1", "|C:\\X.EXE"));
    EXPECT_EQ(l.count, 0);
}

TEST_F(Groups, FormatsAShortcutAsItsKeyValue)
{
    group_shortcut s = {"Control Panel", "C:\\DOS64\\SAPPHIRE\\CPANEL.APP"};
    char           out[SHORTCUT_LABEL + SHORTCUT_COMMAND + 2];

    groups_format_shortcut(&s, out, sizeof(out));

    EXPECT_STREQ(out, "Control Panel|C:\\DOS64\\SAPPHIRE\\CPANEL.APP");
}

TEST_F(Groups, AddsGroupsUpToTheLimit)
{
    group_list l{};

    EXPECT_EQ(groups_add(&l, "Games"), &l.list[0]);
    EXPECT_EQ(l.count, 1);
    EXPECT_STREQ(l.list[0].name, "Games");
    EXPECT_EQ(l.list[0].count, 0);

    EXPECT_EQ(groups_add(&l, "Tools"), &l.list[1]);
    EXPECT_EQ(l.count, 2);

    /* An empty name, a duplicate any case, and a full list are refused. */
    EXPECT_EQ(groups_add(&l, ""), nullptr);
    EXPECT_EQ(groups_add(&l, "games"), nullptr);
    EXPECT_EQ(l.count, 2);

    l.count = GROUPS_MAX;
    EXPECT_EQ(groups_add(&l, "One more"), nullptr);
}

TEST_F(Groups, RemovesAGroupShiftingTheOnesAfterIt)
{
    group_list l{};

    groups_add(&l, "One");
    groups_add(&l, "Two");
    groups_add(&l, "Three");
    groups_add_shortcut(&l.list[1], "T", "C:\\T.EXE");

    EXPECT_TRUE(groups_remove(&l, 0));
    ASSERT_EQ(l.count, 2);
    EXPECT_STREQ(l.list[0].name, "Two");
    EXPECT_STREQ(l.list[1].name, "Three");
    ASSERT_EQ(l.list[0].count, 1);
    EXPECT_STREQ(l.list[0].shortcut[0].label, "T");
    EXPECT_EQ(l.list[2].name[0], '\0');

    EXPECT_FALSE(groups_remove(&l, 2));
    EXPECT_FALSE(groups_remove(&l, -1));
    EXPECT_EQ(l.count, 2);
}

TEST_F(Groups, RenamesAGroup)
{
    group_list l{};

    groups_add(&l, "One");
    groups_add(&l, "Two");

    EXPECT_TRUE(groups_rename(&l, 0, "First"));
    EXPECT_STREQ(l.list[0].name, "First");

    /* The same name, another group's name any case, an empty name and a bad index are refused. */
    EXPECT_TRUE(groups_rename(&l, 0, "First"));
    EXPECT_FALSE(groups_rename(&l, 0, "two"));
    EXPECT_FALSE(groups_rename(&l, 0, ""));
    EXPECT_FALSE(groups_rename(&l, 5, "Nope"));
    EXPECT_STREQ(l.list[0].name, "First");
    EXPECT_STREQ(l.list[1].name, "Two");
}

TEST_F(Groups, RemovesAShortcutShiftingTheOnesAfterIt)
{
    group g{};

    groups_add_shortcut(&g, "One", "C:\\ONE.EXE");
    groups_add_shortcut(&g, "Two", "C:\\TWO.EXE");
    groups_add_shortcut(&g, "Three", "C:\\THREE.EXE");

    EXPECT_TRUE(groups_remove_shortcut(&g, 1));
    ASSERT_EQ(g.count, 2);
    EXPECT_STREQ(g.shortcut[0].label, "One");
    EXPECT_STREQ(g.shortcut[1].label, "Three");
    EXPECT_STREQ(g.shortcut[1].command, "C:\\THREE.EXE");
    EXPECT_EQ(g.shortcut[2].label[0], '\0');

    EXPECT_FALSE(groups_remove_shortcut(&g, 2));
    EXPECT_FALSE(groups_remove_shortcut(&g, -1));
    EXPECT_EQ(g.count, 2);
}

}  // namespace