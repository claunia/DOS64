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
 * @file gfx_tests.cpp
 * @brief Unit tests for MAXVIEW's drawing: clipping, fills, frames, patterns, inversion, text, bitmaps and copies.
 */

#include <vector>

#include <gtest/gtest.h>

#include "gfx.h"

namespace
{

/** A small surface, its pitch wider than it, filled with a colour that no drawing uses. */
struct Surface
{
    static constexpr int pitch = 24, width = 16, height = 12;

    std::vector<uint8_t> pixels = std::vector<uint8_t>(pitch * height, 0x55);
    gfx_surface          s;

    Surface() { gfx_init(&s, pixels.data(), pitch, width, height); }

    uint8_t At(int x, int y) const { return pixels[(size_t)y * pitch + x]; }

    /** Pixels of @p colour within the surface. */
    int Count(uint8_t colour) const
    {
        int n = 0;

        for(int y = 0; y < height; y++)
            for(int x = 0; x < width; x++) n += At(x, y) == colour;

        return n;
    }
};

TEST(MaxviewGfx, IntersectAndContain)
{
    gfx_rect r = gfx_intersect({0, 0, 10, 10}, {5, 5, 10, 10});

    EXPECT_EQ(r.x, 5);
    EXPECT_EQ(r.y, 5);
    EXPECT_EQ(r.w, 5);
    EXPECT_EQ(r.h, 5);
    EXPECT_EQ(gfx_intersect({0, 0, 4, 4}, {4, 0, 4, 4}).w, 0);
    EXPECT_TRUE(gfx_contains({2, 2, 3, 3}, 4, 4));
    EXPECT_FALSE(gfx_contains({2, 2, 3, 3}, 5, 4));
}

TEST(MaxviewGfx, FillsStayInTheSurfaceAndTheClip)
{
    Surface t;

    gfx_fill(&t.s, {-4, -4, 100, 100}, GFX_BLUE);
    EXPECT_EQ(t.Count(GFX_BLUE), Surface::width * Surface::height);
    EXPECT_EQ(t.pixels[Surface::width], 0x55);  // Past the width, within the pitch.

    gfx_clip(&t.s, {2, 3, 4, 5});
    gfx_fill(&t.s, {0, 0, 16, 12}, GFX_RED);
    EXPECT_EQ(t.Count(GFX_RED), 20);
    EXPECT_EQ(t.At(2, 3), GFX_RED);
    EXPECT_EQ(t.At(6, 3), GFX_BLUE);

    gfx_unclip(&t.s);
    gfx_pixel(&t.s, 15, 11, GFX_WHITE);
    gfx_pixel(&t.s, 16, 11, GFX_WHITE);
    EXPECT_EQ(t.Count(GFX_WHITE), 1);
}

TEST(MaxviewGfx, FramesAndLines)
{
    Surface t;

    gfx_frame(&t.s, {1, 1, 6, 5}, 1, GFX_BLACK);
    EXPECT_EQ(t.Count(GFX_BLACK), 2 * 6 + 2 * 3);
    EXPECT_EQ(t.At(3, 3), 0x55);

    gfx_hline(&t.s, 0, 10, 16, GFX_GREEN);
    gfx_vline(&t.s, 15, 0, 12, GFX_GREEN);
    EXPECT_EQ(t.Count(GFX_GREEN), 16 + 12 - 1);
}

TEST(MaxviewGfx, PatternsMeetAcrossFills)
{
    Surface a, b;

    gfx_pattern_fill(&a.s, {0, 0, 16, 12}, &gfx_half, GFX_BLACK, GFX_WHITE);
    gfx_pattern_fill(&b.s, {0, 0, 7, 12}, &gfx_half, GFX_BLACK, GFX_WHITE);
    gfx_pattern_fill(&b.s, {7, 0, 9, 12}, &gfx_half, GFX_BLACK, GFX_WHITE);

    EXPECT_EQ(a.pixels, b.pixels);
    EXPECT_EQ(a.Count(GFX_BLACK), a.Count(GFX_WHITE));
    EXPECT_NE(a.At(0, 0), a.At(1, 0));
    EXPECT_NE(a.At(0, 0), a.At(0, 1));
}

TEST(MaxviewGfx, InvertTwiceGivesBack)
{
    Surface t;

    gfx_fill(&t.s, {0, 0, 16, 12}, GFX_BLUE);
    gfx_invert(&t.s, {0, 0, 8, 12});
    EXPECT_EQ(t.At(0, 0), GFX_YELLOW);
    EXPECT_EQ(t.At(8, 0), GFX_BLUE);
    gfx_invert(&t.s, {0, 0, 8, 12});
    EXPECT_EQ(t.Count(GFX_BLUE), Surface::width * Surface::height);
}

TEST(MaxviewGfx, Text)
{
    // A font whose 'A' is a vertical bar in its left column, two rows high.
    std::vector<uint8_t> glyphs(256 * 2, 0);
    glyphs['A' * 2]     = 0x80;
    glyphs['A' * 2 + 1] = 0x80;
    gfx_font font{2, glyphs.data()};
    Surface  t;

    EXPECT_EQ(gfx_text(&t.s, &font, 0, 0, "AA", 2, GFX_RED, -1), 16);
    EXPECT_EQ(t.Count(GFX_RED), 4);
    EXPECT_EQ(t.At(8, 1), GFX_RED);
    EXPECT_EQ(t.At(1, 0), 0x55);  // No background drawn.

    gfx_text(&t.s, &font, 0, 4, "A", 1, GFX_RED, GFX_WHITE);
    EXPECT_EQ(t.Count(GFX_WHITE), 14);
}

TEST(MaxviewGfx, BitmapsDrawTheirMask)
{
    const uint8_t mask[]  = {0xF0, 0xF0};
    const uint8_t image[] = {0xC0, 0x00};
    gfx_bitmap    b{8, 2, mask, image};
    Surface       t;

    gfx_bitmap_draw(&t.s, &b, 4, 4, GFX_BLACK, GFX_WHITE);
    EXPECT_EQ(t.Count(GFX_BLACK), 2);
    EXPECT_EQ(t.Count(GFX_WHITE), 6);
    EXPECT_EQ(t.At(4, 4), GFX_BLACK);
    EXPECT_EQ(t.At(8, 4), 0x55);  // Outside the mask.
}

TEST(MaxviewGfx, CopiesOverlap)
{
    Surface t;

    for(int x = 0; x < 16; x++) gfx_vline(&t.s, x, 0, 12, (uint8_t)x);

    // Down and right, as scrolling does, then back.
    gfx_copy(&t.s, {0, 0, 12, 10}, 2, 1);
    EXPECT_EQ(t.At(2, 1), 0);
    EXPECT_EQ(t.At(13, 10), 11);
    gfx_copy(&t.s, {2, 1, 12, 10}, 0, 0);
    EXPECT_EQ(t.At(0, 0), 0);
    EXPECT_EQ(t.At(11, 9), 11);
}

}  // namespace