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
 * @file groups_tests.cpp
 * @brief Tests of the merger of a package's group shortcuts into MAXVIEW.INI's text (D470).
 */

#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <string>

#include <pkg/groups.h>

namespace
{
class Merge : public ::testing::Test
{
  protected:
    pkg_manifest m;
    char         out[8192];

    void SetUp() override { pkg_manifest_init(&m); }
    void TearDown() override { pkg_manifest_free(&m); }

    void add(const char *group, const char *label, const char *command)
    {
        m.shortcuts = (pkg_group_shortcut *)std::realloc(m.shortcuts,
                                                          (m.shortcut_count + 1) * sizeof(pkg_group_shortcut));
        ASSERT_NE(m.shortcuts, nullptr);

        pkg_group_shortcut *s = &m.shortcuts[m.shortcut_count++];

        std::snprintf(s->group, sizeof(s->group), "%s", group);
        std::snprintf(s->label, sizeof(s->label), "%s", label);
        std::snprintf(s->command, sizeof(s->command), "%s", command);
    }

    std::string merge(const std::string &text, bool remove = false)
    {
        size_t n = 0;

        EXPECT_TRUE(pkg_groups_merge(text.data(), text.size(), &m, remove, out, sizeof(out), &n));
        return std::string(out, n);
    }
};

const char first_start[] = "[Prefs]\r\n"
                           "ConfirmDeletes=1\r\n"
                           "\r\n"
                           "[Group1]\r\n"
                           "Name=Main\r\n"
                           "Shortcut1=Control Panel|C:\\DOS64\\SAPPHIRE\\CPANEL.APP\r\n"
                           "\r\n"
                           "[Group2]\r\n"
                           "Name=Accessories\r\n"
                           "Shortcut1=Calculator|C:\\DOS64\\SAPPHIRE\\CALC.ACC\r\n"
                           "Shortcut2=Clock|C:\\DOS64\\SAPPHIRE\\CLOCK.ACC\r\n";
} // namespace

TEST_F(Merge, InstallIntoAnEmptyFileCreatesTheGroup)
{
    add("Main", "Sapphire Paint", "C:\\APPS\\PAINT\\PAINT.APP");

    EXPECT_EQ(merge(""), "[Group1]\r\nName=Main\r\nShortcut1=Sapphire Paint|C:\\APPS\\PAINT\\PAINT.APP\r\n");
}

TEST_F(Merge, InstallAppendsToTheExistingGroup)
{
    add("Main", "Sapphire Paint", "C:\\APPS\\PAINT\\PAINT.APP");

    std::string merged = merge(first_start);

    // The shortcut goes at the end of Main's section, before the blank line that separates Group2;
    // everything else stays byte for byte.
    const char expected[] = "[Prefs]\r\n"
                            "ConfirmDeletes=1\r\n"
                            "\r\n"
                            "[Group1]\r\n"
                            "Name=Main\r\n"
                            "Shortcut1=Control Panel|C:\\DOS64\\SAPPHIRE\\CPANEL.APP\r\n"
                            "Shortcut2=Sapphire Paint|C:\\APPS\\PAINT\\PAINT.APP\r\n"
                            "\r\n"
                            "[Group2]\r\n"
                            "Name=Accessories\r\n"
                            "Shortcut1=Calculator|C:\\DOS64\\SAPPHIRE\\CALC.ACC\r\n"
                            "Shortcut2=Clock|C:\\DOS64\\SAPPHIRE\\CLOCK.ACC\r\n";

    EXPECT_EQ(merged, std::string(expected));
}

TEST_F(Merge, InstallCreatesAMissingGroupAtTheEnd)
{
    add("Games", "Paint", "C:\\APPS\\PAINT\\PAINT.APP");

    std::string merged = merge(first_start);

    EXPECT_EQ(merged, std::string(first_start) + "\r\n[Group3]\r\nName=Games\r\nShortcut1=Paint|C:\\APPS\\PAINT\\PAINT.APP\r\n");
}

TEST_F(Merge, InstallIsIdempotent)
{
    add("Main", "Sapphire Paint", "C:\\APPS\\PAINT\\PAINT.APP");

    std::string once = merge(first_start);
    std::string twice = merge(once);

    EXPECT_EQ(twice, once);
}

TEST_F(Merge, InstallDedupesByCommandLetterCaseAside)
{
    add("main", "The Panel", "c:\\dos64\\sapphire\\cpanel.app");

    // Main and its Control Panel shortcut are already there, whatever the letter case and the label.
    EXPECT_EQ(merge(first_start), std::string(first_start));
}

TEST_F(Merge, InstallKeepsLfFilesLf)
{
    add("Main", "Paint", "C:\\APPS\\PAINT\\PAINT.APP");

    std::string lf = "[Group1]\nName=Main\nShortcut1=Control Panel|C:\\DOS64\\SAPPHIRE\\CPANEL.APP\n";

    EXPECT_EQ(merge(lf), lf + "Shortcut2=Paint|C:\\APPS\\PAINT\\PAINT.APP\n");
}

TEST_F(Merge, RemoveTakesTheShortcutOut)
{
    add("Accessories", "Clock", "C:\\DOS64\\SAPPHIRE\\CLOCK.ACC");

    std::string merged = merge(first_start, true);

    EXPECT_EQ(merged.find("Shortcut2=Clock"), std::string::npos) << merged;
    EXPECT_NE(merged.find("Shortcut1=Calculator"), std::string::npos) << merged;
    EXPECT_NE(merged.find("Name=Accessories"), std::string::npos) << merged;
}

TEST_F(Merge, RemoveDropsAGroupLeftEmpty)
{
    add("Main", "Control Panel", "C:\\DOS64\\SAPPHIRE\\CPANEL.APP");

    std::string merged = merge(first_start, true);

    // Main had only the Control Panel: its section and the blank line before it go, Accessories stays.
    EXPECT_EQ(merged.find("Name=Main"), std::string::npos) << merged;
    EXPECT_NE(merged.find("Name=Accessories"), std::string::npos) << merged;
    EXPECT_EQ(merged, std::string("[Prefs]\r\nConfirmDeletes=1\r\n\r\n[Group2]\r\nName=Accessories\r\n"
                                  "Shortcut1=Calculator|C:\\DOS64\\SAPPHIRE\\CALC.ACC\r\n"
                                  "Shortcut2=Clock|C:\\DOS64\\SAPPHIRE\\CLOCK.ACC\r\n"));
}

TEST_F(Merge, RemoveFromAMissingGroupChangesNothing)
{
    add("Games", "Paint", "C:\\APPS\\PAINT\\PAINT.APP");

    EXPECT_EQ(merge(first_start, true), std::string(first_start));
}

TEST_F(Merge, RemoveEmptiesTheFile)
{
    add("Main", "Sapphire Paint", "C:\\APPS\\PAINT\\PAINT.APP");

    std::string only = "[Group1]\r\nName=Main\r\nShortcut1=Sapphire Paint|C:\\APPS\\PAINT\\PAINT.APP\r\n";
    size_t      n    = 1;

    EXPECT_TRUE(pkg_groups_merge(only.data(), only.size(), &m, true, out, sizeof(out), &n));
    EXPECT_EQ(n, 0u);
}

TEST_F(Merge, OverflowIsRefused)
{
    add("Main", "Sapphire Paint", "C:\\APPS\\PAINT\\PAINT.APP");

    char   tiny[8];
    size_t n = 0;

    EXPECT_FALSE(pkg_groups_merge("", 0, &m, false, tiny, sizeof(tiny), &n));
}