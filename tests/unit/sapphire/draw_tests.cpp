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
 * @file draw_tests.cpp
 * @brief Unit tests for Sapphire's drawing: clipping, fills, frames, patterns, inversion, text, bitmaps, copies,
 * lines, circles, ellipses, polygons and rounded boxes, in RGBA and indexed pixel formats.
 */

#include <vector>

#include <gtest/gtest.h>

#include <sapphire/draw.h>

/** Compares two colours, for GoogleTest. */
bool operator==(const sap_colour &a, const sap_colour &b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

bool operator!=(const sap_colour &a, const sap_colour &b)
{
    return !(a == b);
}

namespace
{

/** A small RGBA surface, its pitch wider than it, filled with a colour that no drawing uses. */
struct RgbaSurface
{
    static constexpr int pitch = 24 * 4, width = 16, height = 12;

    std::vector<uint8_t> pixels = std::vector<uint8_t>(pitch * height, 0x55);
    sap_surface          s;

    RgbaSurface() { sap_surface_init(&s, pixels.data(), pitch, width, height, SAP_PIXEL_RGBA); }

    sap_colour At(int x, int y) const
    {
        const uint8_t *p = &pixels[(size_t)y * pitch + (size_t)x * 4];
        return {p[0], p[1], p[2], p[3]};
    }

    /** Pixels of @p colour within the surface. */
    int Count(sap_colour colour) const
    {
        int n = 0;

        for(int y = 0; y < height; y++)
            for(int x = 0; x < width; x++) n += At(x, y) == colour;

        return n;
    }
};

/** A small indexed surface with the VGA 16-colour palette. */
struct IndexedSurface
{
    static constexpr int pitch = 24, width = 16, height = 12;

    std::vector<uint8_t>  pixels = std::vector<uint8_t>(pitch * height, 0x55);
    std::vector<sap_colour> palette = std::vector<sap_colour>(256);
    sap_surface           s;

    IndexedSurface()
    {
        sap_colour vga[16] = {SAP_BLACK, SAP_BLUE, SAP_GREEN, SAP_CYAN, SAP_RED, SAP_MAGENTA, SAP_BROWN,
                              SAP_LIGHT_GRAY, SAP_DARK_GRAY, SAP_LIGHT_BLUE, SAP_LIGHT_GREEN, SAP_LIGHT_CYAN,
                              SAP_LIGHT_RED, SAP_LIGHT_MAGENTA, SAP_YELLOW, SAP_WHITE};

        for(int i = 0; i < 16; i++) palette[i] = vga[i];

        sap_surface_init(&s, pixels.data(), pitch, width, height, SAP_PIXEL_INDEXED);
        s.palette = palette.data();
    }

    uint8_t At(int x, int y) const { return pixels[(size_t)y * pitch + x]; }

    int Count(uint8_t colour) const
    {
        int n = 0;

        for(int y = 0; y < height; y++)
            for(int x = 0; x < width; x++) n += At(x, y) == colour;

        return n;
    }
};

TEST(SapphireDraw, IntersectAndContain)
{
    sap_rect r = sap_rect_intersect({0, 0, 10, 10}, {5, 5, 10, 10});

    EXPECT_EQ(r.x, 5);
    EXPECT_EQ(r.y, 5);
    EXPECT_EQ(r.w, 5);
    EXPECT_EQ(r.h, 5);
    EXPECT_EQ(sap_rect_intersect({0, 0, 4, 4}, {4, 0, 4, 4}).w, 0);
    EXPECT_TRUE(sap_rect_contains({2, 2, 3, 3}, 4, 4));
    EXPECT_FALSE(sap_rect_contains({2, 2, 3, 3}, 5, 4));
}

TEST(SapphireDraw, RgbaFillsStayInTheSurfaceAndTheClip)
{
    RgbaSurface t;
    sap_colour  unset = {0x55, 0x55, 0x55, 0x55};

    sap_draw_fill(&t.s, {-4, -4, 100, 100}, SAP_BLUE);
    EXPECT_EQ(t.Count(SAP_BLUE), RgbaSurface::width * RgbaSurface::height);

    /* Past the width, within the pitch: untouched. */
    const uint8_t *past = &t.pixels[RgbaSurface::width * 4];
    EXPECT_EQ(past[0], 0x55);

    sap_surface_clip(&t.s, {2, 3, 4, 5});
    sap_draw_fill(&t.s, {0, 0, 16, 12}, SAP_RED);
    EXPECT_EQ(t.Count(SAP_RED), 20);
    EXPECT_EQ(t.At(2, 3), SAP_RED);
    EXPECT_EQ(t.At(6, 3), SAP_BLUE);

    sap_surface_unclip(&t.s);
    sap_draw_pixel(&t.s, 15, 11, SAP_WHITE);
    sap_draw_pixel(&t.s, 16, 11, SAP_WHITE);
    EXPECT_EQ(t.Count(SAP_WHITE), 1);
    EXPECT_EQ(t.At(0, 0), unset);
}

TEST(SapphireDraw, IndexedFillsMapToNearestPaletteEntry)
{
    IndexedSurface t;

    /* SAP_RED is exactly palette entry 4. */
    sap_draw_fill(&t.s, {0, 0, 16, 12}, SAP_RED);
    EXPECT_EQ(t.Count(4), IndexedSurface::width * IndexedSurface::height);

    /* A colour between red and magenta maps to the nearer. */
    sap_colour near_red = {0xAA, 0x00, 0x55, 0xFF};
    sap_draw_fill(&t.s, {0, 0, 4, 4}, near_red);
    EXPECT_EQ(t.At(0, 0), 4);  /* SAP_RED: distance 0x55^2 vs SAP_MAGENTA's 0x55^2, red wins on order. */
}

TEST(SapphireDraw, FramesAndLines)
{
    RgbaSurface t;
    sap_colour  unset = {0x55, 0x55, 0x55, 0x55};

    sap_draw_frame(&t.s, {1, 1, 6, 5}, 1, SAP_BLACK);
    EXPECT_EQ(t.Count(SAP_BLACK), 2 * 6 + 2 * 3);
    EXPECT_EQ(t.At(3, 3), unset);

    sap_draw_hline(&t.s, 0, 10, 16, SAP_GREEN);
    sap_draw_vline(&t.s, 15, 0, 12, SAP_GREEN);
    EXPECT_EQ(t.Count(SAP_GREEN), 16 + 12 - 1);
}

TEST(SapphireDraw, PatternsMeetAcrossFills)
{
    RgbaSurface a, b;

    sap_draw_pattern_fill(&a.s, {0, 0, 16, 12}, &sap_half, SAP_BLACK, SAP_WHITE);
    sap_draw_pattern_fill(&b.s, {0, 0, 7, 12}, &sap_half, SAP_BLACK, SAP_WHITE);
    sap_draw_pattern_fill(&b.s, {7, 0, 9, 12}, &sap_half, SAP_BLACK, SAP_WHITE);

    EXPECT_EQ(a.pixels, b.pixels);
    EXPECT_EQ(a.Count(SAP_BLACK), a.Count(SAP_WHITE));
    EXPECT_NE(a.At(0, 0), a.At(1, 0));
    EXPECT_NE(a.At(0, 0), a.At(0, 1));
}

TEST(SapphireDraw, InvertTwiceGivesBack)
{
    RgbaSurface t;

    sap_draw_fill(&t.s, {0, 0, 16, 12}, SAP_BLUE);
    sap_draw_invert(&t.s, {0, 0, 8, 12});

    sap_colour inverted = {(uint8_t)~SAP_BLUE.r, (uint8_t)~SAP_BLUE.g, (uint8_t)~SAP_BLUE.b, SAP_BLUE.a};
    EXPECT_EQ(t.At(0, 0), inverted);
    EXPECT_EQ(t.At(8, 0), SAP_BLUE);

    sap_draw_invert(&t.s, {0, 0, 8, 12});
    EXPECT_EQ(t.Count(SAP_BLUE), RgbaSurface::width * RgbaSurface::height);
}

TEST(SapphireDraw, Text)
{
    /* A font whose 'A' is a vertical bar in its left column, two rows high. */
    std::vector<uint8_t> glyphs(256 * 2, 0);
    glyphs['A' * 2]     = 0x80;
    glyphs['A' * 2 + 1] = 0x80;
    sap_bitmap_font font{2, glyphs.data()};
    RgbaSurface     t;
    sap_colour      unset = {0x55, 0x55, 0x55, 0x55};
    sap_colour      none  = {0, 0, 0, 0};

    EXPECT_EQ(sap_draw_text(&t.s, &font, 0, 0, "AA", 2, SAP_RED, none), 16);
    EXPECT_EQ(t.Count(SAP_RED), 4);
    EXPECT_EQ(t.At(8, 1), SAP_RED);
    EXPECT_EQ(t.At(1, 0), unset);  /* No background drawn: transparent. */

    sap_draw_text(&t.s, &font, 0, 4, "A", 1, SAP_RED, SAP_WHITE);
    EXPECT_EQ(t.Count(SAP_WHITE), 14);
}

TEST(SapphireDraw, BitmapsDrawTheirMask)
{
    const uint8_t mask[]  = {0xF0, 0xF0};
    const uint8_t image[] = {0xC0, 0x00};
    sap_bitmap    b{8, 2, mask, image};
    RgbaSurface   t;
    sap_colour    unset = {0x55, 0x55, 0x55, 0x55};

    sap_draw_bitmap(&t.s, &b, 4, 4, SAP_BLACK, SAP_WHITE);
    EXPECT_EQ(t.Count(SAP_BLACK), 2);
    EXPECT_EQ(t.Count(SAP_WHITE), 6);
    EXPECT_EQ(t.At(4, 4), SAP_BLACK);
    EXPECT_EQ(t.At(8, 4), unset);  /* Outside the mask. */
}

TEST(SapphireDraw, CopiesOverlap)
{
    RgbaSurface t;

    for(int x = 0; x < 16; x++)
    {
        sap_colour c = {(uint8_t)x, (uint8_t)x, (uint8_t)x, 0xFF};
        sap_draw_vline(&t.s, x, 0, 12, c);
    }

    /* Down and right, as scrolling does, then back. */
    sap_draw_copy(&t.s, {0, 0, 12, 10}, 2, 1);
    sap_colour c0 = {0, 0, 0, 0xFF}, c11 = {11, 11, 11, 0xFF};
    EXPECT_EQ(t.At(2, 1), c0);
    EXPECT_EQ(t.At(13, 10), c11);

    sap_draw_copy(&t.s, {2, 1, 12, 10}, 0, 0);
    EXPECT_EQ(t.At(0, 0), c0);
    EXPECT_EQ(t.At(11, 9), c11);
}

TEST(SapphireDraw, SaveAndRestore)
{
    RgbaSurface t;

    sap_draw_fill(&t.s, {0, 0, 16, 12}, SAP_BLUE);

    std::vector<uint8_t> saved(sap_draw_save_size({2, 2, 4, 4}, 4));
    sap_draw_save(&t.s, {2, 2, 4, 4}, saved.data(), 4);

    sap_draw_fill(&t.s, {0, 0, 16, 12}, SAP_RED);
    EXPECT_EQ(t.Count(SAP_RED), RgbaSurface::width * RgbaSurface::height);

    sap_draw_restore(&t.s, {2, 2, 4, 4}, saved.data(), 4);
    EXPECT_EQ(t.At(2, 2), SAP_BLUE);
    EXPECT_EQ(t.At(5, 5), SAP_BLUE);
    EXPECT_EQ(t.At(6, 6), SAP_RED);
    EXPECT_EQ(t.Count(SAP_BLUE), 16);
}

TEST(SapphireDraw, LineBresenham)
{
    RgbaSurface t;

    sap_draw_line(&t.s, 0, 0, 15, 11, SAP_WHITE);
    EXPECT_EQ(t.At(0, 0), SAP_WHITE);
    EXPECT_EQ(t.At(15, 11), SAP_WHITE);

    /* A diagonal step: the line passes near the middle. */
    bool any_middle = false;

    for(int x = 6; x <= 9; x++)
        for(int y = 4; y <= 7; y++)
            if(t.At(x, y) == SAP_WHITE) any_middle = true;

    EXPECT_TRUE(any_middle);
}

TEST(SapphireDraw, DiscAndCircle)
{
    RgbaSurface t;
    sap_colour  unset = {0x55, 0x55, 0x55, 0x55};

    sap_draw_disc(&t.s, 8, 6, 3, SAP_RED);
    EXPECT_EQ(t.At(8, 6), SAP_RED);
    EXPECT_EQ(t.At(8, 3), SAP_RED);
    EXPECT_EQ(t.At(0, 0), unset);

    RgbaSurface c;
    sap_draw_circle(&c.s, 8, 6, 3, SAP_GREEN);
    EXPECT_EQ(c.At(8, 3), SAP_GREEN);   /* On the circle. */
    EXPECT_EQ(c.At(8, 6), unset);       /* The centre is not drawn. */
}

TEST(SapphireDraw, Ellipse)
{
    RgbaSurface t;
    sap_colour  unset = {0x55, 0x55, 0x55, 0x55};

    sap_draw_ellipse(&t.s, {2, 2, 12, 8}, SAP_YELLOW);

    /* The ellipse touches the middle of each edge of its bounding box. */
    EXPECT_EQ(t.At(8, 2), SAP_YELLOW);
    EXPECT_EQ(t.At(8, 9), SAP_YELLOW);
    EXPECT_EQ(t.At(2, 6), SAP_YELLOW);
    EXPECT_EQ(t.At(13, 6), SAP_YELLOW);

    /* The corners of the bounding box are outside the ellipse. */
    EXPECT_EQ(t.At(2, 2), unset);
    EXPECT_EQ(t.At(13, 9), unset);
}

TEST(SapphireDraw, PolygonFill)
{
    RgbaSurface t;
    sap_colour  unset = {0x55, 0x55, 0x55, 0x55};

    /* A triangle. */
    sap_point tri[3] = {{8, 1}, {1, 10}, {15, 10}};
    sap_draw_polygon(&t.s, tri, 3, SAP_CYAN);

    EXPECT_EQ(t.At(8, 5), SAP_CYAN);   /* Inside. */
    EXPECT_EQ(t.At(8, 1), SAP_CYAN);   /* The top vertex. */
    EXPECT_EQ(t.At(0, 0), unset);      /* Outside. */
    EXPECT_EQ(t.At(15, 0), unset);     /* Outside. */
}

TEST(SapphireDraw, PolylineDrawsSegments)
{
    RgbaSurface t;

    sap_point points[3] = {{0, 0}, {15, 0}, {15, 11}};
    sap_draw_polyline(&t.s, points, 3, SAP_MAGENTA);

    EXPECT_EQ(t.At(0, 0), SAP_MAGENTA);
    EXPECT_EQ(t.At(15, 0), SAP_MAGENTA);
    EXPECT_EQ(t.At(15, 11), SAP_MAGENTA);
    EXPECT_EQ(t.At(7, 0), SAP_MAGENTA);  /* On the top edge. */
    EXPECT_EQ(t.At(15, 5), SAP_MAGENTA); /* On the right edge. */
}

TEST(SapphireDraw, RoundBox)
{
    RgbaSurface t;
    sap_colour  unset = {0x55, 0x55, 0x55, 0x55};

    sap_draw_round_box(&t.s, {2, 2, 12, 8}, 2, SAP_BLUE);

    /* The centre is filled. */
    EXPECT_EQ(t.At(8, 6), SAP_BLUE);

    /* The very corner is rounded off. */
    EXPECT_EQ(t.At(2, 2), unset);

    /* But near the corner, inside the radius, is filled. */
    EXPECT_EQ(t.At(4, 6), SAP_BLUE);
}

TEST(SapphireDraw, DottedHline)
{
    RgbaSurface t;
    sap_colour  unset = {0x55, 0x55, 0x55, 0x55};

    sap_draw_dotted_hline(&t.s, 0, 5, 16, SAP_WHITE);

    EXPECT_EQ(t.At(0, 5), SAP_WHITE);
    EXPECT_EQ(t.At(1, 5), unset);
    EXPECT_EQ(t.At(2, 5), SAP_WHITE);
    EXPECT_EQ(t.At(3, 5), unset);
}

TEST(SapphireDraw, PatternFillOver)
{
    RgbaSurface t;

    sap_draw_fill(&t.s, {0, 0, 16, 12}, SAP_BLUE);
    sap_draw_pattern_fill_over(&t.s, {0, 0, 16, 12}, &sap_half, SAP_WHITE);

    /* Half the pixels are white, half stay blue. */
    EXPECT_EQ(t.Count(SAP_WHITE), RgbaSurface::width * RgbaSurface::height / 2);
    EXPECT_EQ(t.Count(SAP_BLUE), RgbaSurface::width * RgbaSurface::height / 2);
}

}  // namespace
