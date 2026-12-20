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
 * @file rules_tests.cpp
 * @brief Tests of FILELINK's rules: /D's dates, renaming by a pattern, where /S puts files, /U and the port.
 */

#include <string>

#include <gtest/gtest.h>

#include "rules.h"

namespace
{
std::string renamed(const char *pattern, const char *name)
{
    char out[16];

    fl_rename(pattern, name, out, sizeof(out));
    return out;
}
}  // namespace

TEST(FilelinkRules, Dates)
{
    uint16_t packed = 0;

    // DR DOS's example: /D:5-1-90.
    ASSERT_TRUE(fl_parse_date("5-1-90", FL_DATE_MDY, &packed));
    EXPECT_EQ(packed, fl_pack_date(1990, 5, 1));
    ASSERT_TRUE(fl_parse_date("20.12.26", FL_DATE_DMY, &packed));
    EXPECT_EQ(packed, 0x5D94);
    ASSERT_TRUE(fl_parse_date("2026/12/20", FL_DATE_YMD, &packed));
    EXPECT_EQ(packed, 0x5D94);
    ASSERT_TRUE(fl_parse_date("2-29-2024", FL_DATE_MDY, &packed));

    EXPECT_FALSE(fl_parse_date("2-29-2023", FL_DATE_MDY, &packed));
    EXPECT_FALSE(fl_parse_date("13-1-90", FL_DATE_MDY, &packed));
    EXPECT_FALSE(fl_parse_date("1-1-1979", FL_DATE_MDY, &packed));
    EXPECT_FALSE(fl_parse_date("1-1", FL_DATE_MDY, &packed));
    EXPECT_FALSE(fl_parse_date("1-1-90x", FL_DATE_MDY, &packed));
    EXPECT_FALSE(fl_parse_date("", FL_DATE_MDY, &packed));

    EXPECT_EQ(fl_pack_time(12, 42, 41), 0x6554);
}

TEST(FilelinkRules, Renames)
{
    EXPECT_EQ(renamed("*.*", "REPORT.DOC"), "REPORT.DOC");
    EXPECT_EQ(renamed("", "REPORT.DOC"), "REPORT.DOC");
    EXPECT_EQ(renamed("*.BAK", "REPORT.DOC"), "REPORT.BAK");
    EXPECT_EQ(renamed("NEW.TXT", "REPORT.DOC"), "NEW.TXT");
    EXPECT_EQ(renamed("??X*.*", "REPORT.DOC"), "REXORT.DOC");
    EXPECT_EQ(renamed("*.", "REPORT.DOC"), "REPORT");
    EXPECT_EQ(renamed("*.?", "MAKEFILE"), "MAKEFILE");
}

TEST(FilelinkRules, SubdirectoriesAndUpdates)
{
    EXPECT_STREQ(fl_below("c:\\s", "c:\\s"), "");
    EXPECT_STREQ(fl_below("c:\\s", "c:\\s\\sub\\deep"), "sub\\deep");
    EXPECT_STREQ(fl_below("c:\\", "c:\\sub"), "sub");
    EXPECT_STREQ(fl_below("c:\\long", "c:\\x"), "");

    EXPECT_TRUE(fl_newer(0x5D94, 0x0554, 0x5D93, 0x0554));
    EXPECT_TRUE(fl_newer(0x5D94, 0x0555, 0x5D94, 0x0554));
    EXPECT_FALSE(fl_newer(0x5D94, 0x0554, 0x5D94, 0x0554));
    EXPECT_FALSE(fl_newer(0x5D93, 0x0600, 0x5D94, 0x0554));
}

TEST(FilelinkRules, Ports)
{
    unsigned      port = 0;
    unsigned long baud = 9600;

    EXPECT_EQ(fl_parse_port("com2", &port, &baud), 1);
    EXPECT_EQ(port, 2u);
    EXPECT_EQ(baud, 9600ul);
    EXPECT_EQ(fl_parse_port("COM1:115", &port, &baud), 1);
    EXPECT_EQ(baud, 115200ul);
    EXPECT_EQ(fl_parse_port("COM3:19200", &port, &baud), 1);
    EXPECT_EQ(baud, 19200ul);
    EXPECT_EQ(fl_parse_port("COM1:", &port, &baud), 1);
    EXPECT_EQ(fl_parse_port("COM1:9601", &port, &baud), -1);
    EXPECT_EQ(fl_parse_port("COM5", &port, &baud), 0);
    EXPECT_EQ(fl_parse_port("COMMAND", &port, &baud), 0);
    EXPECT_EQ(fl_parse_port("*.DOC", &port, &baud), 0);

    char text[32];

    fl_thousands(59387904, ',', text, sizeof(text));
    EXPECT_STREQ(text, "59,387,904");
    fl_thousands(458, ',', text, sizeof(text));
    EXPECT_STREQ(text, "458");
    fl_thousands(100000, '.', text, sizeof(text));
    EXPECT_STREQ(text, "100.000");
}