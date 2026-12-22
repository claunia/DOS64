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
 * @file edit_options_tests.cpp
 * @brief RBASIC.INI: QBasic's display defaults, as its Display dialog showed them, read and written.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "edit/options.h"

namespace
{
const uint8_t syntax[RBE_CLASSES] = {0x17, 0x1F, 0x13, 0x1B, 0x17, 0x1A, 0x1E, 0x18, 0x16, 0x1D, 0x1C};
}

TEST(EditOptions, QBasicsDefaults)
{
    rbe_options o;
    rbe_options_default(&o, syntax, false);
    // QBasic 1.1's Display dialog: normal text white on blue, the current statement bright, breakpoints on red.
    EXPECT_EQ(o.normal, 0x17);
    EXPECT_EQ(o.current, 0x1F);
    EXPECT_EQ(o.breakpoint, 0x47);
    EXPECT_EQ(o.tab_stops, 8u);
    EXPECT_TRUE(o.scroll_bars);
    EXPECT_TRUE(o.syntax_checking);
    EXPECT_TRUE(o.highlight);
    EXPECT_EQ(o.syntax[1], 0x1F);
    rbe_options_default(&o, syntax, true);
    EXPECT_FALSE(o.highlight);
    EXPECT_EQ(o.normal, 0x07);
}

TEST(EditOptions, WrittenAndReadBack)
{
    rbe_options o;
    rbe_options_default(&o, syntax, false);
    o.normal      = 0x70;
    o.tab_stops   = 4;
    o.scroll_bars = false;
    o.highlight   = false;
    o.syntax[3]   = 0x1E;
    std::strcpy(o.help_path, "C:\\RB");
    char   buf[1024];
    size_t n = rbe_options_format(&o, buf, sizeof(buf));
    ASSERT_LT(n, sizeof(buf));
    EXPECT_NE(std::string(buf).find("Functions=1E\r\n"), std::string::npos);
    rbe_options back;
    rbe_options_default(&back, syntax, false);
    rbe_options_parse(&back, buf, n);
    EXPECT_EQ(back.normal, 0x70);
    EXPECT_EQ(back.tab_stops, 4u);
    EXPECT_FALSE(back.scroll_bars);
    EXPECT_FALSE(back.highlight);
    EXPECT_EQ(back.syntax[3], 0x1E);
    EXPECT_STREQ(back.help_path, "C:\\RB");
}

TEST(EditOptions, UnknownAndBadValuesKeepTheDefaults)
{
    rbe_options o;
    rbe_options_default(&o, syntax, false);
    const char text[] = "; comment\n[Display]\nNormal=zz\nTabStops=500\nOther=1\n[Colors]\nkeywords = 0F\nLabels=1D\n";
    rbe_options_parse(&o, text, sizeof(text) - 1);
    EXPECT_EQ(o.normal, 0x17);
    EXPECT_EQ(o.tab_stops, 8u);
    EXPECT_EQ(o.syntax[9], 0x1D);
}