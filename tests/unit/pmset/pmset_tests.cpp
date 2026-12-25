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
 * @file pmset_tests.cpp
 * @brief Unit tests for PMSET: its switches, and the POWERSAVE line it writes into CONFIG.SYS.
 */

#include <cstdlib>
#include <cstring>
#include <string>

#include <gtest/gtest.h>

#include "settings.h"

namespace
{

/** CONFIG.SYS's text after PMSET writes @p line into it. */
std::string edit(const std::string &text, const char *line, bool *overridden = nullptr)
{
    size_t      length;
    bool        over;
    char       *out = pmset_edit_config(text.data(), text.size(), line, &length, overridden ? overridden : &over);
    std::string result(out, length);

    std::free(out);
    return result;
}

}  // namespace

TEST(Pmset, ReadsTimes)
{
    unsigned minutes;

    EXPECT_TRUE(pmset_parse_time("10", &minutes));
    EXPECT_EQ(minutes, 10u);
    EXPECT_TRUE(pmset_parse_time("off", &minutes));
    EXPECT_EQ(minutes, 0u);
    EXPECT_TRUE(pmset_parse_time("0", &minutes));
    EXPECT_TRUE(pmset_parse_time("1440", &minutes));
    EXPECT_FALSE(pmset_parse_time("1441", &minutes));
    EXPECT_FALSE(pmset_parse_time("", &minutes));
    EXPECT_FALSE(pmset_parse_time("5m", &minutes));
    EXPECT_FALSE(pmset_parse_time("-1", &minutes));
    EXPECT_FALSE(pmset_parse_time("99999999999999", &minutes));
}

TEST(Pmset, ReadsSwitches)
{
    pmset_minutes m = {1, 2, 3, 4};

    EXPECT_EQ(pmset_switch("/disk:10", &m), PMSET_OK);
    EXPECT_EQ(pmset_switch("/MONITOR:OFF", &m), PMSET_OK);
    EXPECT_EQ(pmset_switch("/Off:60", &m), PMSET_OK);
    EXPECT_EQ(m.disk, 10u);
    EXPECT_EQ(m.monitor, 0u);
    EXPECT_EQ(m.sleep, 3u);
    EXPECT_EQ(m.off, 60u);

    EXPECT_EQ(pmset_switch("/SLEEP", &m), PMSET_BAD_TIME);
    EXPECT_EQ(pmset_switch("/SLEEP:", &m), PMSET_BAD_TIME);
    EXPECT_EQ(pmset_switch("/SLEEP:2000", &m), PMSET_BAD_TIME);
    EXPECT_EQ(pmset_switch("/SCREEN:5", &m), PMSET_BAD_SWITCH);
    EXPECT_EQ(pmset_switch("/D:5", &m), PMSET_BAD_SWITCH);
    EXPECT_EQ(pmset_switch("DISK:5", &m), PMSET_BAD_SWITCH);
}

TEST(Pmset, MakesThePowersaveLine)
{
    char          line[96];
    pmset_minutes m = {10, 5, 0, 60};

    pmset_line(&m, line, sizeof(line));
    EXPECT_STREQ(line, "POWERSAVE=DISK:10,MONITOR:5,OFF:60");

    m = {0, 0, 0, 0};
    pmset_line(&m, line, sizeof(line));
    EXPECT_STREQ(line, "");
}

TEST(Pmset, AddsTheLineBeforeTheFirstBlock)
{
    EXPECT_EQ(edit("FILES=40\r\nBUFFERS=20\r\n", "POWERSAVE=MONITOR:5"),
              "FILES=40\r\nBUFFERS=20\r\nPOWERSAVE=MONITOR:5\r\n");
    EXPECT_EQ(edit("FILES=40\r\n[MENU]\r\nMENUITEM=A\r\n[A]\r\nFILES=50\r\n", "POWERSAVE=OFF:60"),
              "FILES=40\r\nPOWERSAVE=OFF:60\r\n[MENU]\r\nMENUITEM=A\r\n[A]\r\nFILES=50\r\n");

    // A last line without its end gets one; Unix's ends are kept; an empty file gets DOS's.
    EXPECT_EQ(edit("FILES=40", "POWERSAVE=DISK:1"), "FILES=40\r\nPOWERSAVE=DISK:1\r\n");
    EXPECT_EQ(edit("FILES=40\n", "POWERSAVE=DISK:1"), "FILES=40\nPOWERSAVE=DISK:1\n");
    EXPECT_EQ(edit("", "POWERSAVE=DISK:1"), "POWERSAVE=DISK:1\r\n");
}

TEST(Pmset, ReplacesTheLineEveryItemRuns)
{
    EXPECT_EQ(edit("powersave = disk:5\r\nFILES=40\r\n", "POWERSAVE=DISK:10"), "POWERSAVE=DISK:10\r\nFILES=40\r\n");

    // In [COMMON] too; the last one is replaced and the others taken out.
    EXPECT_EQ(edit("POWERSAVE=DISK:1\r\n[COMMON]\r\nPOWERSAVE=DISK:2\r\n", "POWERSAVE=OFF:9"),
              "[COMMON]\r\nPOWERSAVE=OFF:9\r\n");

    // A word that only starts the same is another directive.
    EXPECT_EQ(edit("POWERSAVER=1\r\n", "POWERSAVE=DISK:1"), "POWERSAVER=1\r\nPOWERSAVE=DISK:1\r\n");
}

TEST(Pmset, TakesTheLineOutWhenEverythingIsNever)
{
    EXPECT_EQ(edit("FILES=40\r\nPOWERSAVE=DISK:5\r\nBUFFERS=9", ""), "FILES=40\r\nBUFFERS=9");
    EXPECT_EQ(edit("FILES=40\r\n", ""), "FILES=40\r\n");
}

TEST(Pmset, LeavesAnItemsOwnLineAndSaysSo)
{
    bool overridden = false;

    EXPECT_EQ(edit("[MENU]\r\nMENUITEM=A\r\n[A]\r\nPOWERSAVE=OFF:5\r\n", "POWERSAVE=DISK:3", &overridden),
              "POWERSAVE=DISK:3\r\n[MENU]\r\nMENUITEM=A\r\n[A]\r\nPOWERSAVE=OFF:5\r\n");
    EXPECT_TRUE(overridden);

    edit("FILES=40\r\n", "POWERSAVE=DISK:3", &overridden);
    EXPECT_FALSE(overridden);
}