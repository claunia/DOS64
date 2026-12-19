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
 * @file doc_tests.cpp
 * @brief Unit tests for SYSINFO's documents: headings, pairs, wrapped text, tables and bars laid out in lines.
 */

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "doc.h"

namespace
{

std::vector<std::string> layout(const doc &d, int width, std::vector<line_kind> *kinds = nullptr)
{
    doc_lines                lines;
    std::vector<std::string> out;

    doc_layout(&d, width, &lines);

    for(size_t i = 0; i < lines.count; i++)
    {
        out.push_back(lines.lines[i].text);

        if(kinds) kinds->push_back(lines.lines[i].kind);
    }

    doc_lines_free(&lines);
    return out;
}

}  // namespace

TEST(SysinfoDoc, HeadingsAndPairs)
{
    doc                    d;
    std::vector<line_kind> kinds;

    doc_init(&d);
    doc_heading(&d, "Processor");
    doc_pair(&d, "Vendor", "%s", "GenuineIntel");
    doc_pair(&d, "Family", "%d", 6);
    doc_heading(&d, "Memory");
    doc_pair(&d, "Total", "%u MB", 512u);

    auto lines = layout(d, 60, &kinds);

    ASSERT_EQ(lines.size(), 6u);
    EXPECT_EQ(lines[0], "Processor");
    EXPECT_EQ(kinds[0], LINE_HEADING);
    EXPECT_EQ(lines[1], "  Vendor  GenuineIntel") << "names as wide as the longest of the run";
    EXPECT_EQ(lines[2], "  Family  6");
    EXPECT_EQ(kinds[3], LINE_BLANK) << "a blank line before a heading";
    EXPECT_EQ(lines[5], "  Total  512 MB");
    doc_free(&d);
}

TEST(SysinfoDoc, LongValuesWrapUnderThemselves)
{
    doc d;

    doc_init(&d);
    doc_pair(&d, "Flags", "fpu vme de pse tsc msr pae mce cx8 apic sep mtrr pge mca cmov");

    auto lines = layout(d, 40);

    ASSERT_GE(lines.size(), 2u);
    EXPECT_EQ(lines[0].substr(0, 9), "  Flags  ");
    EXPECT_EQ(lines[1].substr(0, 9), "         ") << "under the value";

    for(auto &l : lines) EXPECT_LE(l.size(), 40u) << l;

    doc_free(&d);
}

TEST(SysinfoDoc, Tables)
{
    doc d;

    doc_init(&d);
    doc_table(&d, "Device\tVendor\t>Size");
    doc_row(&d, "%s\t%s\t%s", "hd0", "QEMU", "640 MB");
    doc_row(&d, "%s\t%s\t%s", "cd0", "QEMU DVD-ROM", "0 MB");

    std::vector<line_kind> kinds;
    auto                   lines = layout(d, 79, &kinds);

    ASSERT_EQ(lines.size(), 3u);
    EXPECT_EQ(kinds[0], LINE_TABLE_HEADING);
    EXPECT_EQ(lines[0], "  Device  Vendor          Size");
    EXPECT_EQ(lines[1], "  hd0     QEMU          640 MB");
    EXPECT_EQ(lines[2], "  cd0     QEMU DVD-ROM    0 MB");

    // A table too wide cuts its last columns.
    auto narrow = layout(d, 24);

    for(auto &l : narrow) EXPECT_LE(l.size(), 24u) << l;

    doc_free(&d);
}

TEST(SysinfoDoc, Bars)
{
    doc d;

    doc_init(&d);
    doc_bar(&d, "Integer", 50, 100, "%d MIPS", 1234);

    doc_lines lines;

    doc_layout(&d, 40, &lines);
    ASSERT_EQ(lines.count, 1u);
    EXPECT_EQ(lines.lines[0].kind, LINE_BAR);
    EXPECT_EQ(lines.lines[0].split, 11);
    EXPECT_EQ(lines.lines[0].width, 40 - 11 - 9 - 1);

    std::string text = lines.lines[0].text;

    EXPECT_EQ(text.substr(0, 11), "  Integer  ");
    EXPECT_EQ(text.substr(11, 19), "#########..........");
    EXPECT_EQ(text.substr(31), "1234 MIPS");
    doc_lines_free(&lines);
    doc_free(&d);
}