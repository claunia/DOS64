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
 * @file schemes_tests.cpp
 * @brief Unit tests for MAXVIEW's colour schemes: DR DOS 6's colour sets, GEM's colours, patterns and palette.
 */

#include <cstring>

#include <gtest/gtest.h>

#include "schemes.h"

namespace
{

int Bits(const gfx_pattern &p)
{
    int n = 0;

    for(uint8_t row : p.rows)
        for(int b = 0; b < 8; b++) n += (row >> b) & 1;

    return n;
}

bool Same(const ui_fill &a, const ui_fill &b)
{ return !memcmp(a.pattern.rows, b.pattern.rows, 8) && a.foreground == b.foreground && a.background == b.background; }

TEST(MaxviewSchemes, DrDos6Sets)
{
    scheme_list l;

    schemes_defaults(&l);
    ASSERT_EQ(l.count, 8);
    EXPECT_STREQ(l.sets[0].name, "Monochrome");
    EXPECT_STREQ(l.sets[7].name, "Sunset");
    EXPECT_STREQ(l.sets[l.current].name, "Color");
}

TEST(MaxviewSchemes, Patterns)
{
    // GEM's dither patterns go from an eighth of the pixels to all of them.
    for(int style = 1; style <= 8; style++) EXPECT_EQ(Bits(*schemes_pattern(style)), style * 8) << style;

    EXPECT_EQ(schemes_pattern(0), schemes_pattern(1));
    EXPECT_EQ(schemes_pattern(12), schemes_pattern(8));
    EXPECT_EQ(memcmp(schemes_pattern(4), &gfx_half, sizeof(gfx_pattern)), 0);
}

TEST(MaxviewSchemes, ColoursAndPalette)
{
    EXPECT_EQ(schemes_colour(0), GFX_WHITE);
    EXPECT_EQ(schemes_colour(1), GFX_BLACK);
    EXPECT_EQ(schemes_colour(4), GFX_LIGHT_BLUE);
    EXPECT_EQ(schemes_colour(8), GFX_LIGHT_GRAY);
    EXPECT_EQ(schemes_colour(11), GFX_GREEN);

    uint8_t rgb[16][3];

    schemes_palette(rgb);

    // GEM's full colours are full, unlike VGA's light ones; its dark ones are VGA's.
    EXPECT_EQ(rgb[GFX_LIGHT_BLUE][0], 0x00);
    EXPECT_EQ(rgb[GFX_LIGHT_BLUE][2], 0xFF);
    EXPECT_EQ(rgb[GFX_LIGHT_CYAN][1], 0xFF);
    EXPECT_EQ(rgb[GFX_LIGHT_GRAY][0], 0xA8);
    EXPECT_EQ(rgb[GFX_GREEN][1], 0xA8);
    EXPECT_EQ(rgb[GFX_WHITE][0], 0xFF);
}

TEST(MaxviewSchemes, Fills)
{
    ui_fill solid = schemes_fill({6, 6, SCHEME_SOLID, 0}), hollow = schemes_fill({4, 2, SCHEME_HOLLOW, 3});

    EXPECT_EQ(Bits(solid.pattern), 64);
    EXPECT_EQ(solid.foreground, GFX_YELLOW);
    EXPECT_EQ(Bits(hollow.pattern), 64);
    EXPECT_EQ(hollow.foreground, GFX_WHITE);

    ui_fill pattern = schemes_fill({4, 5, SCHEME_PATTERN, 5});

    EXPECT_EQ(Bits(pattern.pattern), 40);
    EXPECT_EQ(pattern.foreground, GFX_LIGHT_BLUE);
    EXPECT_EQ(pattern.background, GFX_LIGHT_CYAN);
}

TEST(MaxviewSchemes, ColorIsTheDefaultTheme)
{
    scheme_list l;
    ui_theme    t = ui_default_theme(), d = t;

    schemes_defaults(&l);
    schemes_apply(&l.sets[1], &t);

    EXPECT_TRUE(Same(t.title, d.title));
    EXPECT_TRUE(Same(t.info, d.info));
    EXPECT_TRUE(Same(t.inactive, d.inactive));
    EXPECT_TRUE(Same(t.desktop, d.desktop));
    EXPECT_TRUE(Same(t.track, d.track));
    EXPECT_TRUE(Same(t.face, d.face));
}

}  // namespace