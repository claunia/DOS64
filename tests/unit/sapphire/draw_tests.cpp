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

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "sap_draw.h"
#include "sap_text_xform.h"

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
    /* The pixel past the width went nowhere: the pitch padding keeps its fill byte. */
    EXPECT_EQ(t.pixels[11 * RgbaSurface::pitch + 16 * 4], 0x55);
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

TEST(SapphireDraw, ShadowDithersTheOffsetBandsOnly)
{
    RgbaSurface t;

    sap_draw_fill(&t.s, {0, 0, 16, 12}, SAP_WHITE);
    sap_draw_shadow(&t.s, {4, 3, 6, 5}, 4, SAP_BLACK);

    /* The right band: 4 wide, abutting the frame, from 4 below the top to 4 below the bottom. */
    EXPECT_EQ(t.At(11, 7), SAP_BLACK);  /* (11+7) even: the dither's set pixel. */
    EXPECT_EQ(t.At(10, 7), SAP_WHITE);  /* (10+7) odd: what was beneath shows. */
    EXPECT_EQ(t.At(10, 6), SAP_WHITE);  /* Above the band: the offset starts it 4 below the top. */
    EXPECT_EQ(t.At(10, 10), SAP_BLACK); /* (10+10) even, inside the band. */
    EXPECT_EQ(t.At(13, 11), SAP_BLACK); /* The band reaches 4 below the bottom, (13+11) even. */
    EXPECT_EQ(t.At(10, 11), SAP_WHITE); /* (10+11) odd. */

    /* The bottom band: 4 tall, from 4 right of the left edge, corner included. */
    EXPECT_EQ(t.At(8, 8), SAP_BLACK);   /* (8+8) even. */
    EXPECT_EQ(t.At(9, 8), SAP_WHITE);   /* (9+8) odd. */
    EXPECT_EQ(t.At(7, 8), SAP_WHITE);   /* Left of the band: the offset starts it 4 in. */
    EXPECT_EQ(t.At(12, 10), SAP_BLACK); /* The corner, (12+10) even. */
    EXPECT_EQ(t.At(14, 8), SAP_WHITE);  /* Beyond the offset's reach. */

    /* The rectangle itself is untouched. */
    EXPECT_EQ(t.At(5, 5), SAP_WHITE);
    EXPECT_EQ(t.At(9, 7), SAP_WHITE);   /* The rect's own bottom-right corner pixel. */
    EXPECT_EQ(t.Count(SAP_BLACK), 14);  /* 10 in the right band, 12 in the bottom, 8 shared in the corner. */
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
    sap_bitmap_font bitmap{2, glyphs.data()};
    sap_font        font{SAP_FONT_BITMAP, 2, &bitmap, nullptr};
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

/* ----- Off-screen surfaces (D402). */

TEST(SapphireDraw, SurfaceNewFree)
{
    sap_surface *s = sap_surface_new(32, 24, SAP_PIXEL_RGBA);
    ASSERT_NE(s, nullptr);

    EXPECT_EQ(s->width, 32);
    EXPECT_EQ(s->height, 24);
    EXPECT_EQ(s->format, SAP_PIXEL_RGBA);
    EXPECT_EQ(s->scale, 1);
    EXPECT_NE(s->pixels, nullptr);

    /* Draw on it and read back. */
    sap_draw_fill(s, {0, 0, 32, 24}, SAP_RED);

    const uint8_t *p = (const uint8_t *)s->pixels;
    EXPECT_EQ(p[0], SAP_RED.r);
    EXPECT_EQ(p[1], SAP_RED.g);
    EXPECT_EQ(p[2], SAP_RED.b);

    sap_surface_free(s);
}

TEST(SapphireDraw, SurfaceScale)
{
    sap_surface *s = sap_surface_new(64, 48, SAP_PIXEL_RGBA);
    ASSERT_NE(s, nullptr);

    sap_surface_set_scale(s, 2);
    EXPECT_EQ(s->scale, 2);

    /* At scale 2, the Sapphire pixel dimensions are halved. */
    sap_surface_unclip(s);
    EXPECT_EQ(s->clip.w, 32);
    EXPECT_EQ(s->clip.h, 24);

    sap_surface_free(s);
}

/* ----- Writing modes (D402). */

TEST(SapphireDraw, WriteModeReplace)
{
    RgbaSurface t;
    sap_surface_set_write_mode(&t.s, SAP_WRITE_REPLACE);

    sap_draw_fill(&t.s, {0, 0, 16, 12}, SAP_BLUE);
    sap_draw_pixel(&t.s, 5, 5, SAP_RED);

    EXPECT_EQ(t.At(5, 5), SAP_RED);
}

TEST(SapphireDraw, WriteModeXor)
{
    RgbaSurface t;

    sap_draw_fill(&t.s, {0, 0, 16, 12}, SAP_BLUE);

    sap_surface_set_write_mode(&t.s, SAP_WRITE_XOR);
    sap_draw_pixel(&t.s, 5, 5, SAP_WHITE);

    /* XOR with white inverts. */
    sap_colour xored = t.At(5, 5);
    EXPECT_NE(xored, SAP_BLUE);
    EXPECT_NE(xored, SAP_WHITE);

    /* XOR again gives the original back. */
    sap_draw_pixel(&t.s, 5, 5, SAP_WHITE);
    EXPECT_EQ(t.At(5, 5), SAP_BLUE);
}

TEST(SapphireDraw, WriteModeTransparent)
{
    RgbaSurface t;

    sap_draw_fill(&t.s, {0, 0, 16, 12}, SAP_BLUE);

    sap_surface_set_write_mode(&t.s, SAP_WRITE_TRANSPARENT);

    /* A fully transparent pixel leaves what is there. */
    sap_draw_pixel(&t.s, 5, 5, {0, 0, 0, 0});
    EXPECT_EQ(t.At(5, 5), SAP_BLUE);

    /* A visible pixel replaces, without blending. */
    sap_draw_pixel(&t.s, 6, 6, {0xFF, 0xFF, 0xFF, 0x80});
    EXPECT_EQ(t.At(6, 6), (sap_colour{0xFF, 0xFF, 0xFF, 0x80}));
}

TEST(SapphireDraw, WriteModeReverseTransparent)
{
    RgbaSurface t;

    sap_draw_fill(&t.s, {0, 0, 16, 12}, SAP_BLUE);

    sap_surface_set_write_mode(&t.s, SAP_WRITE_REVERSE_TRANSPARENT);

    /* A visible pixel leaves what is there. */
    sap_draw_pixel(&t.s, 5, 5, SAP_WHITE);
    EXPECT_EQ(t.At(5, 5), SAP_BLUE);

    /* A fully transparent pixel is drawn. */
    sap_draw_pixel(&t.s, 6, 6, {0x11, 0x22, 0x33, 0x00});
    EXPECT_EQ(t.At(6, 6), (sap_colour{0x11, 0x22, 0x33, 0x00}));
}

TEST(SapphireDraw, Clip)
{
    RgbaSurface t;
    sap_colour unset = {0x55, 0x55, 0x55, 0x55};

    sap_surface_clip(&t.s, {4, 4, 8, 4});

    sap_draw_fill(&t.s, {0, 0, 16, 12}, SAP_GREEN);

    /* Inside the clip. */
    EXPECT_EQ(t.At(5, 5), SAP_GREEN);
    EXPECT_EQ(t.At(11, 7), SAP_GREEN);

    /* Outside the clip. */
    EXPECT_EQ(t.At(0, 0), unset);
    EXPECT_EQ(t.At(3, 5), unset);
    EXPECT_EQ(t.At(12, 5), unset);
    EXPECT_EQ(t.At(5, 3), unset);
    EXPECT_EQ(t.At(5, 8), unset);

    /* Unclip restores the whole surface. */
    sap_surface_unclip(&t.s);
    sap_draw_pixel(&t.s, 0, 0, SAP_RED);
    EXPECT_EQ(t.At(0, 0), SAP_RED);
}

/* ----- Line styles (D402). */

TEST(SapphireDraw, LineStyledSolid)
{
    RgbaSurface t;
    sap_colour unset = {0x55, 0x55, 0x55, 0x55};

    sap_draw_line_styled(&t.s, 0, 5, 15, 5, SAP_WHITE, SAP_LINE_SOLID, 1);

    /* A solid line draws every pixel. */
    for(int x = 0; x < 16; x++) EXPECT_EQ(t.At(x, 5), SAP_WHITE) << "x=" << x;
}

TEST(SapphireDraw, LineStyledDotted)
{
    RgbaSurface t;
    sap_colour unset = {0x55, 0x55, 0x55, 0x55};

    sap_draw_line_styled(&t.s, 0, 5, 15, 5, SAP_WHITE, SAP_LINE_DOTTED, 1);

    /* Dotted: every other pixel. */
    EXPECT_EQ(t.At(0, 5), SAP_WHITE);
    EXPECT_EQ(t.At(1, 5), unset);
    EXPECT_EQ(t.At(2, 5), SAP_WHITE);
    EXPECT_EQ(t.At(3, 5), unset);
}

TEST(SapphireDraw, LineStyledDashed)
{
    RgbaSurface t;
    sap_colour unset = {0x55, 0x55, 0x55, 0x55};

    sap_draw_line_styled(&t.s, 0, 5, 15, 5, SAP_WHITE, SAP_LINE_DASHED, 1);

    /* Dashed: long dashes with gaps. The exact pattern depends on the implementation,
     * but there should be both drawn and undrawn pixels. */
    int drawn = 0, undrawn = 0;
    for(int x = 0; x < 16; x++)
    {
        if(t.At(x, 5) == SAP_WHITE) drawn++;
        else undrawn++;
    }
    EXPECT_GT(drawn, 0);
    EXPECT_GT(undrawn, 0);
}

TEST(SapphireDraw, LineStyledWidth)
{
    RgbaSurface t;

    /* Width 3 draws three parallel lines. */
    sap_draw_line_styled(&t.s, 0, 5, 15, 5, SAP_WHITE, SAP_LINE_SOLID, 3);

    EXPECT_EQ(t.At(5, 4), SAP_WHITE);
    EXPECT_EQ(t.At(5, 5), SAP_WHITE);
    EXPECT_EQ(t.At(5, 6), SAP_WHITE);
}

/* ----- Flood fill (D402). */

/* A region as large as the surface is filled to its last row. */
TEST(SapphireDraw, FloodFillFillsTheWholeSurface)
{
    RgbaSurface t;

    sap_draw_flood_fill(&t.s, 0, 0, SAP_RED);

    for(int y = 0; y < RgbaSurface::height; y++)
        for(int x = 0; x < RgbaSurface::width; x++) ASSERT_EQ(t.At(x, y), SAP_RED) << x << "," << y;
}

/* A comb's teeth, each a run of its own in the row next to the spine, are all filled. */
TEST(SapphireDraw, FloodFillReachesEveryTooth)
{
    RgbaSurface t;

    for(int x = 1; x < RgbaSurface::width; x += 2) sap_draw_fill(&t.s, {x, 0, 1, 11}, SAP_BLUE);

    sap_draw_flood_fill(&t.s, 0, 11, SAP_RED);

    for(int x = 0; x < RgbaSurface::width; x += 2) EXPECT_EQ(t.At(x, 0), SAP_RED) << x;
}

TEST(SapphireDraw, FloodFill)
{
    RgbaSurface t;
    sap_colour unset = {0x55, 0x55, 0x55, 0x55};

    /* Draw a blue box wall, then flood fill inside it. */
    sap_draw_fill(&t.s, {2, 2, 12, 8}, SAP_BLUE);
    sap_draw_fill(&t.s, {4, 4, 8, 4}, unset);

    sap_draw_flood_fill(&t.s, 6, 6, SAP_RED);

    /* Inside the wall is now red. */
    EXPECT_EQ(t.At(6, 6), SAP_RED);
    EXPECT_EQ(t.At(5, 5), SAP_RED);

    /* The wall is still blue. */
    EXPECT_EQ(t.At(2, 2), SAP_BLUE);
    EXPECT_EQ(t.At(3, 3), SAP_BLUE);

    /* Outside the wall is unchanged. */
    EXPECT_EQ(t.At(0, 0), unset);
}

TEST(SapphireDraw, FloodFillRespectsClip)
{
    RgbaSurface t;
    sap_colour unset = {0x55, 0x55, 0x55, 0x55};

    sap_surface_clip(&t.s, {0, 0, 8, 6});

    sap_draw_flood_fill(&t.s, 4, 3, SAP_RED);

    /* Inside the clip is filled. */
    EXPECT_EQ(t.At(4, 3), SAP_RED);
    EXPECT_EQ(t.At(7, 5), SAP_RED);

    /* Outside the clip is not. */
    EXPECT_EQ(t.At(10, 3), unset);
    EXPECT_EQ(t.At(4, 10), unset);
}

/* ----- Arcs and pie slices (D402). */

TEST(SapphireDraw, Arc)
{
    RgbaSurface t;
    sap_colour unset = {0x55, 0x55, 0x55, 0x55};

    /* A full circle arc (0 to 3600 tenths of a degree). */
    sap_draw_arc(&t.s, {2, 2, 12, 8}, 0, 3600, SAP_WHITE);

    /* Some pixels should be drawn. */
    int drawn = 0;
    for(int y = 0; y < 12; y++)
        for(int x = 0; x < 16; x++)
            if(t.At(x, y) == SAP_WHITE) drawn++;

    EXPECT_GT(drawn, 0);
}

TEST(SapphireDraw, PieSlice)
{
    RgbaSurface t;
    sap_colour unset = {0x55, 0x55, 0x55, 0x55};

    /* A 90-degree pie slice (0 to 900 tenths). */
    sap_draw_pie_slice(&t.s, {2, 2, 12, 8}, 0, 900, SAP_GREEN);

    /* Some pixels should be filled. */
    int filled = 0;
    for(int y = 0; y < 12; y++)
        for(int x = 0; x < 16; x++)
            if(t.At(x, y) == SAP_GREEN) filled++;

    EXPECT_GT(filled, 0);
}

/* A sweep of the whole circle draws all of it, its left side as well as its right. */
TEST(SapphireDraw, ArcOfTheWholeCircleDrawsAllOfIt)
{
    RgbaSurface t;

    sap_draw_arc(&t.s, {2, 2, 12, 8}, 0, 3600, SAP_WHITE);

    EXPECT_EQ(t.At(14, 6), SAP_WHITE);
    EXPECT_EQ(t.At(2, 6), SAP_WHITE);
    EXPECT_EQ(t.At(8, 2), SAP_WHITE);
    EXPECT_EQ(t.At(8, 10), SAP_WHITE);
}

/* Each quadrant's slice fills that quadrant only: 90 to 180 degrees is the upper left. */
TEST(SapphireDraw, PieSliceFillsItsOwnQuadrant)
{
    RgbaSurface t;
    sap_colour  unset = t.At(0, 0);

    sap_draw_pie_slice(&t.s, {2, 2, 12, 8}, 900, 1800, SAP_GREEN);

    EXPECT_EQ(t.At(5, 4), SAP_GREEN);  /* Upper left. */
    EXPECT_EQ(t.At(11, 4), unset);     /* Upper right. */
    EXPECT_EQ(t.At(5, 8), unset);      /* Lower left. */
    EXPECT_EQ(t.At(11, 8), unset);     /* Lower right. */
}

TEST(SapphireDraw, PieSliceOfTheLowerRightQuadrant)
{
    RgbaSurface t;
    sap_colour  unset = t.At(0, 0);

    sap_draw_pie_slice(&t.s, {2, 2, 12, 8}, 2700, 3600, SAP_GREEN);

    EXPECT_EQ(t.At(11, 8), SAP_GREEN);
    EXPECT_EQ(t.At(5, 8), unset);
    EXPECT_EQ(t.At(5, 4), unset);
}

/* ----- Mouse cursors (D402). */

TEST(SapphireDraw, CursorArrow)
{
    RgbaSurface t;
    sap_colour unset = {0x55, 0x55, 0x55, 0x55};

    sap_draw_cursor(&t.s, &sap_cursor_arrow, 4, 4, SAP_WHITE, SAP_BLACK);

    /* The hotspot pixel is drawn. */
    sap_colour at_hot = t.At(4, 4);
    EXPECT_TRUE(at_hot == SAP_WHITE || at_hot == SAP_BLACK);

    /* Some pixels around the hotspot are drawn. */
    int drawn = 0;
    for(int y = 0; y < 12; y++)
        for(int x = 0; x < 16; x++)
            if(t.At(x, y) != unset) drawn++;

    EXPECT_GT(drawn, 0);
}

TEST(SapphireDraw, CursorHourglass)
{
    RgbaSurface t;
    sap_colour unset = {0x55, 0x55, 0x55, 0x55};

    sap_draw_cursor(&t.s, &sap_cursor_hourglass, 8, 6, SAP_WHITE, SAP_BLACK);

    int drawn = 0;
    for(int y = 0; y < 12; y++)
        for(int x = 0; x < 16; x++)
            if(t.At(x, y) != unset) drawn++;

    EXPECT_GT(drawn, 0);
}

TEST(SapphireDraw, CursorCross)
{
    RgbaSurface t;
    sap_colour unset = {0x55, 0x55, 0x55, 0x55};

    sap_draw_cursor(&t.s, &sap_cursor_cross, 8, 6, SAP_WHITE, SAP_BLACK);

    int drawn = 0;
    for(int y = 0; y < 12; y++)
        for(int x = 0; x < 16; x++)
            if(t.At(x, y) != unset) drawn++;

    EXPECT_GT(drawn, 0);
}

/* ----- Colour images (D402). */

TEST(SapphireDraw, ImageNewDrawFree)
{
    RgbaSurface t;
    sap_colour unset = {0x55, 0x55, 0x55, 0x55};

    /* A 4x4 RGBA image, all red. */
    uint8_t pixels[4 * 4 * 4];
    for(int i = 0; i < 16; i++)
    {
        pixels[i * 4 + 0] = SAP_RED.r;
        pixels[i * 4 + 1] = SAP_RED.g;
        pixels[i * 4 + 2] = SAP_RED.b;
        pixels[i * 4 + 3] = SAP_RED.a;
    }

    sap_image *img = sap_image_new(4, 4, SAP_PIXEL_RGBA, pixels);
    ASSERT_NE(img, nullptr);

    sap_draw_image(&t.s, img, 2, 2);

    EXPECT_EQ(t.At(2, 2), SAP_RED);
    EXPECT_EQ(t.At(5, 5), SAP_RED);
    EXPECT_EQ(t.At(0, 0), unset);

    sap_image_free(img);
}

TEST(SapphireDraw, ImageTransparency)
{
    RgbaSurface t;

    /* Fill the surface blue, then draw an image with some transparent pixels. */
    sap_draw_fill(&t.s, {0, 0, 16, 12}, SAP_BLUE);

    uint8_t pixels[4 * 4 * 4];
    for(int i = 0; i < 16; i++)
    {
        pixels[i * 4 + 0] = SAP_RED.r;
        pixels[i * 4 + 1] = SAP_RED.g;
        pixels[i * 4 + 2] = SAP_RED.b;
        /* Every other pixel is transparent. */
        pixels[i * 4 + 3] = (i % 2 == 0) ? 255 : 0;
    }

    sap_image *img = sap_image_new(4, 4, SAP_PIXEL_RGBA, pixels);
    ASSERT_NE(img, nullptr);

    sap_draw_image(&t.s, img, 0, 0);

    /* Opaque pixels are red, transparent ones stay blue. */
    EXPECT_EQ(t.At(0, 0), SAP_RED);   /* i=0, opaque. */
    EXPECT_EQ(t.At(1, 0), SAP_BLUE);  /* i=1, transparent. */
    EXPECT_EQ(t.At(2, 0), SAP_RED);   /* i=2, opaque. */

    sap_image_free(img);
}

/* ----- Blit (D402). */

TEST(SapphireDraw, Blit)
{
    RgbaSurface t;

    sap_surface *src = sap_surface_new(8, 8, SAP_PIXEL_RGBA);
    ASSERT_NE(src, nullptr);

    sap_draw_fill(src, {0, 0, 8, 8}, SAP_GREEN);

    sap_draw_blit(&t.s, 4, 4, src, {0, 0, 8, 8});

    EXPECT_EQ(t.At(4, 4), SAP_GREEN);
    EXPECT_EQ(t.At(11, 11), SAP_GREEN);

    sap_colour unset = {0x55, 0x55, 0x55, 0x55};
    EXPECT_EQ(t.At(0, 0), unset);
    EXPECT_EQ(t.At(3, 3), unset);

    sap_surface_free(src);
}

TEST(SapphireDraw, BlitTransparent)
{
    RgbaSurface t;

    sap_draw_fill(&t.s, {0, 0, 16, 12}, SAP_BLUE);

    sap_surface *src = sap_surface_new(4, 4, SAP_PIXEL_RGBA);
    ASSERT_NE(src, nullptr);

    /* Half the source pixels are transparent (alpha 0). */
    uint8_t *sp = (uint8_t *)src->pixels;
    for(int i = 0; i < 16; i++)
    {
        sp[i * 4 + 0] = SAP_RED.r;
        sp[i * 4 + 1] = SAP_RED.g;
        sp[i * 4 + 2] = SAP_RED.b;
        sp[i * 4 + 3] = (i % 2 == 0) ? 255 : 0;
    }

    sap_draw_blit(&t.s, 0, 0, src, {0, 0, 4, 4});

    /* Opaque source pixels replace, transparent ones leave the destination. */
    EXPECT_EQ(t.At(0, 0), SAP_RED);
    EXPECT_EQ(t.At(1, 0), SAP_BLUE);

    sap_surface_free(src);
}

TEST(SapphireDraw, PixelDrawsOnlyInsideTheSurfaceAndTheClip)
{
    RgbaSurface t;
    sap_colour  unset = {0x55, 0x55, 0x55, 0x55};

    sap_draw_pixel(&t.s, 3, 4, SAP_RED);
    EXPECT_EQ(t.At(3, 4), SAP_RED);

    /* Outside the surface: negative coordinates, and past the width or the height. */
    sap_draw_pixel(&t.s, -1, 4, SAP_GREEN);
    sap_draw_pixel(&t.s, 3, -1, SAP_GREEN);
    sap_draw_pixel(&t.s, 16, 4, SAP_GREEN);  /* Past the width, within the pitch. */
    sap_draw_pixel(&t.s, 3, 12, SAP_GREEN); /* Past the height. */
    EXPECT_EQ(t.Count(SAP_GREEN), 0);
    EXPECT_EQ(t.At(0, 4), unset);
    EXPECT_EQ(t.At(3, 0), unset);
    /* The pitch padding past the width is untouched. */
    const uint8_t *past = &t.pixels[4 * RgbaSurface::pitch + 16 * 4];
    EXPECT_EQ(past[0], 0x55);

    /* The clip bounds pixels too. */
    sap_surface_clip(&t.s, {2, 2, 4, 4});
    sap_draw_pixel(&t.s, 0, 0, SAP_BLUE);
    sap_draw_pixel(&t.s, 3, 3, SAP_BLUE);
    EXPECT_EQ(t.At(0, 0), unset);
    EXPECT_EQ(t.At(3, 3), SAP_BLUE);
}

TEST(SapphireDraw, AlphaBlendsWithWhatIsThere)
{
    RgbaSurface t;

    /* A semi-transparent colour blends per channel: (src*a + dst*(255-a))/255. */
    sap_draw_fill(&t.s, {0, 0, 16, 12}, SAP_BLUE);
    sap_colour half_white = {0xFF, 0xFF, 0xFF, 128};
    sap_colour blended    = {0x80, 0x80, 0xD4, 0xFF};

    sap_draw_pixel(&t.s, 5, 5, half_white);
    EXPECT_EQ(t.At(5, 5), blended);
    EXPECT_EQ(t.At(4, 5), SAP_BLUE); /* Untouched neighbours. */

    /* A fill blends every pixel of its rectangle. */
    sap_draw_fill(&t.s, {0, 0, 4, 4}, half_white);
    EXPECT_EQ(t.At(0, 0), blended);
    EXPECT_EQ(t.At(3, 3), blended);
    EXPECT_EQ(t.At(4, 4), SAP_BLUE);

    /* Alpha 0 leaves the pixel untouched in the replace mode; alpha 255 replaces. */
    sap_colour clear = {0xFF, 0x00, 0x00, 0x00};
    sap_draw_pixel(&t.s, 8, 8, clear);
    EXPECT_EQ(t.At(8, 8), SAP_BLUE);
    sap_draw_pixel(&t.s, 9, 9, SAP_RED);
    EXPECT_EQ(t.At(9, 9), SAP_RED);
}

TEST(SapphireDraw, ScaleDrawsBlocks)
{
    RgbaSurface t;
    sap_colour  unset = {0x55, 0x55, 0x55, 0x55};

    /* At scale 2 a Sapphire pixel is a 2x2 block of display pixels. */
    sap_surface_set_scale(&t.s, 2);
    sap_draw_pixel(&t.s, 3, 2, SAP_RED);
    EXPECT_EQ(t.At(6, 4), SAP_RED);
    EXPECT_EQ(t.At(7, 4), SAP_RED);
    EXPECT_EQ(t.At(6, 5), SAP_RED);
    EXPECT_EQ(t.At(7, 5), SAP_RED);
    EXPECT_EQ(t.At(5, 4), unset);
    EXPECT_EQ(t.At(8, 4), unset);
    EXPECT_EQ(t.At(6, 3), unset);
    EXPECT_EQ(t.At(6, 6), unset);
    EXPECT_EQ(t.Count(SAP_RED), 4);
}

/* ----- The text effects (D269), on a fixed 8x8 bitmap font. */

/** A fixed 8x8 font whose 'A' is the given eight row bytes; the glyph store outlives the font. */
static sap_font effect_font(std::vector<uint8_t> &glyphs, sap_bitmap_font &bitmap, const uint8_t rows[8])
{
    glyphs.assign(256 * 8, 0);
    for(int r = 0; r < 8; r++) glyphs['A' * 8 + r] = rows[r];
    bitmap = sap_bitmap_font{8, glyphs.data()};
    return sap_font{SAP_FONT_BITMAP, 8, &bitmap, nullptr};
}

TEST(SapphireDrawEffects, BoldPlotsEveryInkPixelTwiceAndAdvances)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    const uint8_t        rows[8] = {0x80, 0, 0, 0, 0, 0, 0, 0};  /* one ink pixel, top left */
    sap_font             font = effect_font(glyphs, bitmap, rows);
    sap_text_attr        attr{SAP_TEXT_BOLD};
    RgbaSurface          t;
    sap_colour           unset = {0x55, 0x55, 0x55, 0x55};
    sap_colour           none  = {0, 0, 0, 0};

    int end = sap_draw_text_ex(&t.s, &font, 2, 2, "A", 1, SAP_RED, none, &attr);

    EXPECT_EQ(end, 2 + 8 + 1) << "bold widens the advance by one";
    EXPECT_EQ(t.At(2, 2), SAP_RED);
    EXPECT_EQ(t.At(3, 2), SAP_RED) << "the smear pixel";
    EXPECT_EQ(t.At(4, 2), unset);
    EXPECT_EQ(t.Count(SAP_RED), 2);
}

TEST(SapphireDrawEffects, ItalicShiftsTheUpperRowsRight)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    const uint8_t        rows[8] = {0x80, 0, 0, 0, 0, 0, 0, 0x80};  /* ink at rows 0 and 7 */
    sap_font             font = effect_font(glyphs, bitmap, rows);
    sap_text_attr        attr{SAP_TEXT_ITALIC};
    RgbaSurface          t;
    sap_colour           unset = {0x55, 0x55, 0x55, 0x55};
    sap_colour           none  = {0, 0, 0, 0};

    int end = sap_draw_text_ex(&t.s, &font, 2, 2, "A", 1, SAP_RED, none, &attr);

    EXPECT_EQ(end, 2 + 8) << "italic does not change the advance";
    EXPECT_EQ(t.At(3, 2), SAP_RED) << "row 0 shifts right by (8-1-0)/4 = 1";
    EXPECT_EQ(t.At(2, 2), unset);
    EXPECT_EQ(t.At(2, 9), SAP_RED) << "row 7 does not shift";
    EXPECT_EQ(t.At(3, 9), unset);
}

/* Ink that italic or bold moves into the clip from a column left of it is drawn: a clipped redraw matches. */
TEST(SapphireDrawEffects, InkShiftedIntoTheClipFromItsLeftIsDrawn)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    const uint8_t        rows[8] = {0x80, 0, 0, 0, 0, 0, 0, 0};  /* one ink pixel, top left */
    sap_font             font = effect_font(glyphs, bitmap, rows);
    sap_text_attr        italic{SAP_TEXT_ITALIC}, bold{SAP_TEXT_BOLD};
    RgbaSurface          t, u;
    sap_colour           none = {0, 0, 0, 0};

    sap_surface_clip(&t.s, {3, 0, 8, 12});
    sap_draw_text_ex(&t.s, &font, 2, 2, "A", 1, SAP_RED, none, &italic);
    EXPECT_EQ(t.At(3, 2), SAP_RED) << "row 0's pixel shifts from column 2 to 3";

    sap_surface_clip(&u.s, {3, 0, 8, 12});
    sap_draw_text_ex(&u.s, &font, 2, 2, "A", 1, SAP_RED, none, &bold);
    EXPECT_EQ(u.At(3, 2), SAP_RED) << "the bold smear of column 2 lands in column 3";
    EXPECT_EQ(u.At(2, 2), (sap_colour{0x55, 0x55, 0x55, 0x55})) << "column 2 itself stays outside";
}

TEST(SapphireDrawEffects, LightPlotsEveryOtherInkPixel)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    const uint8_t        rows[8] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};  /* a full block */
    sap_font             font = effect_font(glyphs, bitmap, rows);
    sap_text_attr        attr{SAP_TEXT_LIGHT};
    RgbaSurface          t;
    sap_colour           unset = {0x55, 0x55, 0x55, 0x55};
    sap_colour           none  = {0, 0, 0, 0};

    sap_draw_text_ex(&t.s, &font, 2, 2, "A", 1, SAP_RED, none, &attr);

    EXPECT_EQ(t.Count(SAP_RED), 32) << "half of the 64 ink pixels, where column + row is even";
    EXPECT_EQ(t.At(2, 2), SAP_RED);
    EXPECT_EQ(t.At(3, 2), unset);
}

TEST(SapphireDrawEffects, OutlinedPlotsOnlyTheEdgePixels)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    const uint8_t        rows[8] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};  /* a full block */
    sap_font             font = effect_font(glyphs, bitmap, rows);
    sap_text_attr        attr{SAP_TEXT_OUTLINED};
    RgbaSurface          t;
    sap_colour           unset = {0x55, 0x55, 0x55, 0x55};
    sap_colour           none  = {0, 0, 0, 0};

    sap_draw_text_ex(&t.s, &font, 2, 2, "A", 1, SAP_RED, none, &attr);

    EXPECT_EQ(t.Count(SAP_RED), 28) << "the border of the 8x8 block: 8*2 + 6*2";
    EXPECT_EQ(t.At(2, 2), SAP_RED) << "a corner is an edge";
    EXPECT_EQ(t.At(5, 5), unset) << "the interior is hollow";
}

TEST(SapphireDrawEffects, UnderlinedDrawsALineUnderTheText)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    const uint8_t        rows[8] = {0x80, 0, 0, 0, 0, 0, 0, 0};
    sap_font             font = effect_font(glyphs, bitmap, rows);
    sap_text_attr        attr{SAP_TEXT_UNDERLINED};
    RgbaSurface          t;
    sap_colour           unset = {0x55, 0x55, 0x55, 0x55};
    sap_colour           none  = {0, 0, 0, 0};

    int end = sap_draw_text_ex(&t.s, &font, 2, 2, "A", 1, SAP_RED, none, &attr);

    EXPECT_EQ(end, 2 + 8);
    EXPECT_EQ(t.At(2, 9), SAP_RED) << "the line at the cell's last row, from the text's start";
    EXPECT_EQ(t.At(9, 9), SAP_RED) << "to the pen's end";
    EXPECT_EQ(t.At(10, 9), unset);
    EXPECT_EQ(t.Count(SAP_RED), 9) << "eight line pixels and the one ink pixel";
}

TEST(SapphireDrawEffects, BoldWorksOnProportionalFontsToo)
{
    /* A proportional font: 'A' is an 8-pixel full block in a one-byte-a-row atlas. */
    std::vector<uint8_t> atlas(8, 0xFF);
    uint8_t              widths[1] = {8};
    sap_bitmap_font      bitmap{8, atlas.data(), 'A', 'A', widths, 1, 7};
    sap_font             font{SAP_FONT_BITMAP, 8, &bitmap, nullptr};
    sap_text_attr        attr{SAP_TEXT_BOLD};
    RgbaSurface          t;
    sap_colour           none = {0, 0, 0, 0};

    int end = sap_draw_text_ex(&t.s, &font, 2, 2, "A", 1, SAP_RED, none, &attr);

    EXPECT_EQ(end, 2 + 8 + 1);
    EXPECT_EQ(t.Count(SAP_RED), 72) << "the block smeared one column right: 9 columns of 8 rows";
}

TEST(SapphireDrawEffects, MeasureExIncludesTheEffects)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    const uint8_t        rows[8] = {0x80, 0, 0, 0, 0, 0, 0, 0};
    sap_font             font = effect_font(glyphs, bitmap, rows);
    int                  w = 0, h = 0;

    sap_font_measure_ex(&font, "AA", 2, &w, &h, nullptr);
    EXPECT_EQ(w, 16);

    sap_text_attr bold{SAP_TEXT_BOLD};
    sap_font_measure_ex(&font, "AA", 2, &w, &h, &bold);
    EXPECT_EQ(w, 18) << "bold adds one pixel of advance a character";

    sap_text_attr italic{SAP_TEXT_ITALIC};
    sap_font_measure_ex(&font, "A", 1, &w, &h, &italic);
    EXPECT_EQ(w, 8 + (8 - 1) / 4) << "italic adds the top row's shear";

    sap_text_attr both{SAP_TEXT_BOLD | SAP_TEXT_ITALIC};
    sap_font_measure_ex(&font, "A", 1, &w, &h, &both);
    EXPECT_EQ(w, 8 + 1 + (8 - 1) / 4);
}

/* ----- The right-angle rotations (D269), on a fixed 8x8 bitmap font. */

TEST(SapphireDrawRotation, Rotate90TurnsTheBlockAboutItsTopLeft)
{
    /* One ink pixel at the unrotated block's top-left; a quarter turn clockwise sends it to the
     *  block's top-right. */
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    const uint8_t        rows[8] = {0x80, 0, 0, 0, 0, 0, 0, 0};
    sap_font             font = effect_font(glyphs, bitmap, rows);
    sap_text_attr        attr{0, SAP_TEXT_ROTATE_90};
    RgbaSurface          t;
    sap_colour           unset = {0x55, 0x55, 0x55, 0x55};
    sap_colour           none  = {0, 0, 0, 0};

    int end = sap_draw_text_ex(&t.s, &font, 2, 2, "A", 1, SAP_RED, none, &attr);

    EXPECT_EQ(end, 2 + 8) << "a quarter turn returns the x past the rotated block's right edge";
    EXPECT_EQ(t.At(9, 2), SAP_RED) << "the top-left ink pixel turns to the top-right";
    EXPECT_EQ(t.At(2, 2), unset);
    EXPECT_EQ(t.Count(SAP_RED), 1);
}

TEST(SapphireDrawRotation, Rotate180TurnsTheBlockUpsideDown)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    const uint8_t        rows[8] = {0x80, 0, 0, 0, 0, 0, 0, 0};
    sap_font             font = effect_font(glyphs, bitmap, rows);
    sap_text_attr        attr{0, SAP_TEXT_ROTATE_180};
    RgbaSurface          t;
    sap_colour           unset = {0x55, 0x55, 0x55, 0x55};
    sap_colour           none  = {0, 0, 0, 0};

    int end = sap_draw_text_ex(&t.s, &font, 2, 2, "A", 1, SAP_RED, none, &attr);

    EXPECT_EQ(end, 2 + 8);
    EXPECT_EQ(t.At(9, 9), SAP_RED) << "the top-left ink pixel turns to the bottom-right";
    EXPECT_EQ(t.At(2, 2), unset);
    EXPECT_EQ(t.Count(SAP_RED), 1);
}

TEST(SapphireDrawRotation, Rotate270TurnsTheBlockTheOtherWay)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    const uint8_t        rows[8] = {0x80, 0, 0, 0, 0, 0, 0, 0};
    sap_font             font = effect_font(glyphs, bitmap, rows);
    sap_text_attr        attr{0, SAP_TEXT_ROTATE_270};
    RgbaSurface          t;
    sap_colour           unset = {0x55, 0x55, 0x55, 0x55};
    sap_colour           none  = {0, 0, 0, 0};

    int end = sap_draw_text_ex(&t.s, &font, 2, 2, "A", 1, SAP_RED, none, &attr);

    EXPECT_EQ(end, 2 + 8);
    EXPECT_EQ(t.At(2, 9), SAP_RED) << "the top-left ink pixel turns to the bottom-left";
    EXPECT_EQ(t.At(2, 2), unset);
    EXPECT_EQ(t.Count(SAP_RED), 1);
}

TEST(SapphireDrawRotation, Rotate90ReadsTopToBottom)
{
    /* Two characters, each with an ink pixel at its cell's top-left: at 90 they stack downwards. */
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    const uint8_t        rows[8] = {0x80, 0, 0, 0, 0, 0, 0, 0};
    sap_font             font = effect_font(glyphs, bitmap, rows);
    sap_text_attr        attr{0, SAP_TEXT_ROTATE_90};
    RgbaSurface          t;
    sap_colour           none = {0, 0, 0, 0};

    int end = sap_draw_text_ex(&t.s, &font, 2, 2, "AA", 2, SAP_RED, none, &attr);

    EXPECT_EQ(end, 2 + 8) << "the block is the font's height wide";
    EXPECT_EQ(t.At(9, 2), SAP_RED) << "the first character's ink";
    EXPECT_EQ(t.At(9, 10), SAP_RED) << "the second character's ink, one advance below";
    EXPECT_EQ(t.Count(SAP_RED), 2);
}

TEST(SapphireDrawRotation, MeasureExSwapsTheBlockDimensions)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    const uint8_t        rows[8] = {0x80, 0, 0, 0, 0, 0, 0, 0};
    sap_font             font = effect_font(glyphs, bitmap, rows);
    int                  w = 0, h = 0;

    sap_font_measure_ex(&font, "AA", 2, &w, &h, nullptr);
    EXPECT_EQ(w, 16);
    EXPECT_EQ(h, 8);

    sap_text_attr r90{0, SAP_TEXT_ROTATE_90};
    sap_font_measure_ex(&font, "AA", 2, &w, &h, &r90);
    EXPECT_EQ(w, 8) << "a quarter turn swaps the block's width and height";
    EXPECT_EQ(h, 16);

    sap_text_attr r180{0, SAP_TEXT_ROTATE_180};
    sap_font_measure_ex(&font, "AA", 2, &w, &h, &r180);
    EXPECT_EQ(w, 16);
    EXPECT_EQ(h, 8);

    sap_text_attr r270{0, SAP_TEXT_ROTATE_270};
    sap_font_measure_ex(&font, "AA", 2, &w, &h, &r270);
    EXPECT_EQ(w, 8);
    EXPECT_EQ(h, 16);

    /* The effects compose with the rotation: bold widens the unrotated ink, which the quarter turn
     *  becomes the height. */
    sap_text_attr bold90{SAP_TEXT_BOLD, SAP_TEXT_ROTATE_90};
    sap_font_measure_ex(&font, "AA", 2, &w, &h, &bold90);
    EXPECT_EQ(w, 8);
    EXPECT_EQ(h, 18);
}

TEST(SapphireDrawRotation, UnderlineTurnsWithTheText)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    const uint8_t        rows[8] = {0x80, 0, 0, 0, 0, 0, 0, 0};
    sap_font             font = effect_font(glyphs, bitmap, rows);
    sap_colour           unset = {0x55, 0x55, 0x55, 0x55};
    sap_colour           none  = {0, 0, 0, 0};

    /* At 90 the underline runs down the block's left edge. */
    {
        sap_text_attr attr{SAP_TEXT_UNDERLINED, SAP_TEXT_ROTATE_90};
        RgbaSurface   t;

        sap_draw_text_ex(&t.s, &font, 2, 2, "A", 1, SAP_RED, none, &attr);

        EXPECT_EQ(t.At(2, 2), SAP_RED);
        EXPECT_EQ(t.At(2, 9), SAP_RED) << "the line runs down the left edge";
        EXPECT_EQ(t.At(2, 10), unset);
        EXPECT_EQ(t.At(3, 5), unset);
    }

    /* At 180 it runs along the block's top edge. */
    {
        sap_text_attr attr{SAP_TEXT_UNDERLINED, SAP_TEXT_ROTATE_180};
        RgbaSurface   t;

        sap_draw_text_ex(&t.s, &font, 2, 2, "A", 1, SAP_RED, none, &attr);

        EXPECT_EQ(t.At(2, 2), SAP_RED);
        EXPECT_EQ(t.At(9, 2), SAP_RED) << "the line runs along the top edge";
        EXPECT_EQ(t.At(10, 2), unset);
        EXPECT_EQ(t.At(5, 3), unset);
    }

    /* At 270 it runs down the block's right edge. */
    {
        sap_text_attr attr{SAP_TEXT_UNDERLINED, SAP_TEXT_ROTATE_270};
        RgbaSurface   t;

        sap_draw_text_ex(&t.s, &font, 2, 2, "A", 1, SAP_RED, none, &attr);

        EXPECT_EQ(t.At(9, 2), SAP_RED);
        EXPECT_EQ(t.At(9, 9), SAP_RED) << "the line runs down the right edge";
        EXPECT_EQ(t.At(9, 10), unset);
        EXPECT_EQ(t.At(8, 5), unset);
    }
}

/* ----- The text alignment and justification (D269), on a fixed 8x8 bitmap font. */

TEST(SapphireDrawAlign, LayoutCompute)
{
    /* The shared layout helpers, directly. */
    text_layout l = text_layout_compute(SAP_TEXT_ALIGN_LEFT, 20, 8, 1);
    EXPECT_EQ(l.offset, 0);
    EXPECT_EQ(l.extra, 0);
    EXPECT_EQ(l.gaps, 0);

    l = text_layout_compute(SAP_TEXT_ALIGN_CENTER, 20, 8, 1);
    EXPECT_EQ(l.offset, 6) << "(20 - 8) / 2";

    l = text_layout_compute(SAP_TEXT_ALIGN_RIGHT, 20, 8, 1);
    EXPECT_EQ(l.offset, 12) << "20 - 8";

    /* No box: no layout, whatever the alignment. */
    l = text_layout_compute(SAP_TEXT_ALIGN_CENTER, 0, 8, 1);
    EXPECT_EQ(l.offset, 0);

    /* Justify: the extra spreads over the gaps, the remainder to the first gaps. */
    l = text_layout_compute(SAP_TEXT_JUSTIFY, 20, 8, 3);
    EXPECT_EQ(l.offset, 0);
    EXPECT_EQ(l.extra, 12);
    EXPECT_EQ(l.gaps, 2);
    EXPECT_EQ(text_justify_share(&l, 0), 6);
    EXPECT_EQ(text_justify_share(&l, 1), 6);

    l = text_layout_compute(SAP_TEXT_JUSTIFY, 21, 8, 3);
    EXPECT_EQ(l.extra, 13);
    EXPECT_EQ(text_justify_share(&l, 0), 7) << "the remainder goes to the first gap";
    EXPECT_EQ(text_justify_share(&l, 1), 6);

    /* One character has no gaps: nothing to spread over. */
    l = text_layout_compute(SAP_TEXT_JUSTIFY, 20, 8, 1);
    EXPECT_EQ(l.gaps, 0);
    EXPECT_EQ(text_justify_share(&l, 0), 0);

    /* An overflowing text is not overlapped: the extra clamps to zero. */
    l = text_layout_compute(SAP_TEXT_JUSTIFY, 4, 8, 2);
    EXPECT_EQ(l.extra, 0);
}

TEST(SapphireDrawAlign, CenterCentresTheInkInTheBox)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    const uint8_t        rows[8] = {0x80, 0, 0, 0, 0, 0, 0, 0};
    sap_font             font = effect_font(glyphs, bitmap, rows);
    sap_text_attr        attr{0, 0, SAP_TEXT_ALIGN_CENTER, 16};
    RgbaSurface          t;
    sap_colour           unset = {0x55, 0x55, 0x55, 0x55};
    sap_colour           none  = {0, 0, 0, 0};

    int end = sap_draw_text_ex(&t.s, &font, 2, 2, "A", 1, SAP_RED, none, &attr);

    EXPECT_EQ(t.At(6, 2), SAP_RED) << "the ink shifts right by (16 - 8) / 2 = 4";
    EXPECT_EQ(t.At(2, 2), unset);
    EXPECT_EQ(t.Count(SAP_RED), 1);
    EXPECT_EQ(end, 2 + 4 + 8) << "the pen ends after the shifted text";
}

TEST(SapphireDrawAlign, RightEndsTheInkAtTheBoxEdge)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    const uint8_t        rows[8] = {0x80, 0, 0, 0, 0, 0, 0, 0};
    sap_font             font = effect_font(glyphs, bitmap, rows);
    sap_text_attr        attr{0, 0, SAP_TEXT_ALIGN_RIGHT, 16};
    RgbaSurface          t;
    sap_colour           unset = {0x55, 0x55, 0x55, 0x55};
    sap_colour           none  = {0, 0, 0, 0};

    int end = sap_draw_text_ex(&t.s, &font, 2, 2, "A", 1, SAP_RED, none, &attr);

    EXPECT_EQ(t.At(10, 2), SAP_RED) << "the ink shifts right by 16 - 8 = 8";
    EXPECT_EQ(t.At(2, 2), unset);
    EXPECT_EQ(t.Count(SAP_RED), 1);
    EXPECT_EQ(end, 2 + 8 + 8);
}

TEST(SapphireDrawAlign, JustifySpreadsTheCharacters)
{
    /* "AA" in a box of 20: the natural 16, plus 4 of extra space in the one gap. */
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    const uint8_t        rows[8] = {0x80, 0, 0, 0, 0, 0, 0, 0};
    sap_font             font = effect_font(glyphs, bitmap, rows);
    sap_text_attr        attr{0, 0, SAP_TEXT_JUSTIFY, 20};
    RgbaSurface          t;
    sap_colour           unset = {0x55, 0x55, 0x55, 0x55};
    sap_colour           none  = {0, 0, 0, 0};

    int end = sap_draw_text_ex(&t.s, &font, 2, 2, "AA", 2, SAP_RED, none, &attr);

    EXPECT_EQ(t.At(2, 2), SAP_RED) << "the first character stays at the box's left edge";
    EXPECT_EQ(t.At(14, 2), SAP_RED) << "the second character moves right by the gap's 4";
    EXPECT_EQ(t.At(10, 2), unset) << "where the second character would sit unjustified";
    EXPECT_EQ(t.Count(SAP_RED), 2);
    EXPECT_EQ(end, 2 + 20) << "the pen ends at the box's right edge";
}

TEST(SapphireDrawAlign, AlignIsIgnoredWithoutABox)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    const uint8_t        rows[8] = {0x80, 0, 0, 0, 0, 0, 0, 0};
    sap_font             font = effect_font(glyphs, bitmap, rows);
    sap_text_attr        attr{0, 0, SAP_TEXT_ALIGN_CENTER, 0};
    RgbaSurface          t;
    sap_colour           none = {0, 0, 0, 0};

    sap_draw_text_ex(&t.s, &font, 2, 2, "A", 1, SAP_RED, none, &attr);

    EXPECT_EQ(t.At(2, 2), SAP_RED);
    EXPECT_EQ(t.Count(SAP_RED), 1);
}

TEST(SapphireDrawAlign, MeasureExReturnsTheBox)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    const uint8_t        rows[8] = {0x80, 0, 0, 0, 0, 0, 0, 0};
    sap_font             font = effect_font(glyphs, bitmap, rows);
    int                  w = 0, h = 0;

    sap_text_attr center{0, 0, SAP_TEXT_ALIGN_CENTER, 16};
    sap_font_measure_ex(&font, "A", 1, &w, &h, &center);
    EXPECT_EQ(w, 16) << "a box makes the block the box";
    EXPECT_EQ(h, 8);

    sap_text_attr rotated{0, SAP_TEXT_ROTATE_90, SAP_TEXT_ALIGN_CENTER, 16};
    sap_font_measure_ex(&font, "A", 1, &w, &h, &rotated);
    EXPECT_EQ(w, 8) << "a quarter turn swaps the box's dimensions";
    EXPECT_EQ(h, 16);
}

TEST(SapphireDrawAlign, UnderlineSpansTheAlignedText)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    const uint8_t        rows[8] = {0x80, 0, 0, 0, 0, 0, 0, 0};
    sap_font             font = effect_font(glyphs, bitmap, rows);
    sap_text_attr        attr{SAP_TEXT_UNDERLINED, 0, SAP_TEXT_ALIGN_CENTER, 16};
    RgbaSurface          t;
    sap_colour           unset = {0x55, 0x55, 0x55, 0x55};
    sap_colour           none  = {0, 0, 0, 0};

    sap_draw_text_ex(&t.s, &font, 2, 2, "A", 1, SAP_RED, none, &attr);

    /* The ink sits at (6, 2); the underline runs under it, from the ink's start to the pen's end. */
    EXPECT_EQ(t.At(6, 9), SAP_RED);
    EXPECT_EQ(t.At(13, 9), SAP_RED);
    EXPECT_EQ(t.At(14, 9), unset) << "the line stops at the pen's end";
    EXPECT_EQ(t.At(5, 9), unset) << "the line starts at the text's start";
    EXPECT_EQ(t.At(2, 9), unset);
}

TEST(SapphireDrawAlign, BoxAndRotationCompose)
{
    /* Centre in a box of 16, then a quarter turn: the block is 8 wide and 16 tall, and the ink, at
     *  the unrotated offset (4, 0), turns to the screen position (9, 6). */
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    const uint8_t        rows[8] = {0x80, 0, 0, 0, 0, 0, 0, 0};
    sap_font             font = effect_font(glyphs, bitmap, rows);
    sap_text_attr        attr{0, SAP_TEXT_ROTATE_90, SAP_TEXT_ALIGN_CENTER, 16};
    RgbaSurface          t;
    sap_colour           none = {0, 0, 0, 0};

    int end = sap_draw_text_ex(&t.s, &font, 2, 2, "A", 1, SAP_RED, none, &attr);

    EXPECT_EQ(t.At(9, 6), SAP_RED);
    EXPECT_EQ(t.Count(SAP_RED), 1);
    EXPECT_EQ(end, 2 + 8) << "the rotated block is the font's height wide";
}

/* ----- The text encodings (D269), on a fixed 8x8 bitmap font. */

/** A fixed 8x8 font with a glyph at CP437's 0x82 (é) besides 'A', for the encoding tests. */
static sap_font encoding_font(std::vector<uint8_t> &glyphs, sap_bitmap_font &bitmap)
{
    glyphs.assign(256 * 8, 0);
    glyphs['A' * 8 + 0]  = 0x40;  /* the 'A' glyph's ink at column 1 */
    glyphs[0x82 * 8 + 0] = 0x80;  /* the 0x82 glyph's ink at column 0 */
    bitmap = sap_bitmap_font{8, glyphs.data()};
    return sap_font{SAP_FONT_BITMAP, 8, &bitmap, nullptr};
}

TEST(SapphireDrawEncoding, Utf8MapsThroughTheCodePage)
{
    /* UTF-8's é (U+00E9) maps to CP437's byte 0x82, whose glyph draws. */
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    sap_font             font = encoding_font(glyphs, bitmap);
    sap_text_attr        attr{0, 0, 0, 0, SAP_TEXT_ENCODING_UTF8, 437};
    RgbaSurface          t;
    sap_colour           unset = {0x55, 0x55, 0x55, 0x55};
    sap_colour           none  = {0, 0, 0, 0};

    int end = sap_draw_text_ex(&t.s, &font, 2, 2, "\xC3\xA9", 2, SAP_RED, none, &attr);

    EXPECT_EQ(t.At(2, 2), SAP_RED) << "the glyph of CP437's 0x82, whose ink is at its column 0";
    EXPECT_EQ(t.At(3, 2), unset) << "not the 'A' glyph's column";
    EXPECT_EQ(t.Count(SAP_RED), 1);
    EXPECT_EQ(end, 2 + 8) << "one character advances once, not per byte";
}

TEST(SapphireDrawEncoding, Utf8SkipsACharacterTheCodePageLacks)
{
    /* U+20AC, the euro sign, is not in CP437: it draws nothing and advances nothing. */
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    sap_font             font = encoding_font(glyphs, bitmap);
    sap_text_attr        attr{0, 0, 0, 0, SAP_TEXT_ENCODING_UTF8, 437};
    RgbaSurface          t;
    sap_colour           none = {0, 0, 0, 0};

    int end = sap_draw_text_ex(&t.s, &font, 2, 2, "A\xE2\x82\xAC", 4, SAP_RED, none, &attr);

    EXPECT_EQ(t.Count(SAP_RED), 1) << "only the 'A' draws";
    EXPECT_EQ(t.At(3, 2), SAP_RED) << "the 'A' glyph's ink at its column 1";
    EXPECT_EQ(end, 2 + 8) << "the unmapped character takes no advance";
}

TEST(SapphireDrawEncoding, CodePageBytesDrawAsTheyAre)
{
    /* The default and the explicit code-page encoding draw a byte as its glyph, as ever. */
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    sap_font             font = encoding_font(glyphs, bitmap);
    sap_colour           none = {0, 0, 0, 0};

    RgbaSurface t;
    int         end = sap_draw_text_ex(&t.s, &font, 2, 2, "\x82", 1, SAP_RED, none, nullptr);

    EXPECT_EQ(t.At(2, 2), SAP_RED);
    EXPECT_EQ(end, 2 + 8);

    sap_text_attr attr{0, 0, 0, 0, SAP_TEXT_ENCODING_CODEPAGE, 437};
    RgbaSurface   u;

    end = sap_draw_text_ex(&u.s, &font, 2, 2, "\x82", 1, SAP_RED, none, &attr);

    EXPECT_EQ(u.At(2, 2), SAP_RED);
    EXPECT_EQ(end, 2 + 8);
}

TEST(SapphireDrawEncoding, MeasureCountsCharactersNotBytes)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    sap_font             font = encoding_font(glyphs, bitmap);
    int                  w = 0, h = 0;

    /* "Aé" in UTF-8 is three bytes but two characters. */
    sap_text_attr utf8{0, 0, 0, 0, SAP_TEXT_ENCODING_UTF8, 437};
    sap_font_measure_ex(&font, "A\xC3\xA9", 3, &w, &h, &utf8);
    EXPECT_EQ(w, 16);
    EXPECT_EQ(h, 8);

    sap_font_measure_ex(&font, "A\xC3\xA9", 3, &w, &h, nullptr);
    EXPECT_EQ(w, 24) << "the default encoding counts the bytes, as ever";
}

TEST(SapphireDrawEncoding, Utf8WorksOnProportionalFontsToo)
{
    /* A proportional font of CP437's 0x80-0x82; UTF-8's é maps to 0x82, in range. */
    std::vector<uint8_t> atlas(16, 0xFF);
    uint8_t              widths[3] = {2, 3, 4};
    sap_bitmap_font      bitmap{8, atlas.data(), 0x80, 0x82, widths, 2, 7};
    sap_font             font{SAP_FONT_BITMAP, 8, &bitmap, nullptr};
    sap_text_attr        attr{0, 0, 0, 0, SAP_TEXT_ENCODING_UTF8, 437};
    sap_colour           none = {0, 0, 0, 0};

    RgbaSurface t;
    int         end = sap_draw_text_ex(&t.s, &font, 2, 2, "\xC3\xA9", 2, SAP_RED, none, &attr);

    EXPECT_EQ(end, 2 + 4) << "the glyph of 0x82 advances by its width";
    EXPECT_EQ(t.Count(SAP_RED), 32) << "four columns of eight rows";

    /* 'A' (0x41) maps to itself but lies outside the font's range: skipped, as ever. */
    RgbaSurface u;
    end = sap_draw_text_ex(&u.s, &font, 2, 2, "A", 1, SAP_RED, none, &attr);
    EXPECT_EQ(end, 2);
    EXPECT_EQ(u.Count(SAP_RED), 0);
}

/** A fixed 8x8 font: every character an 8-pixel cell, so a line holds width / 8 characters. The glyph
 *  store outlives the font. */
static sap_font wrap_font(std::vector<uint8_t> &glyphs, sap_bitmap_font &bitmap)
{
    glyphs.assign(256 * 8, 0);
    bitmap = sap_bitmap_font{8, glyphs.data()};
    return sap_font{SAP_FONT_BITMAP, 8, &bitmap, nullptr};
}

/** The lines a wrap of @p text to @p width pixels gives, as strings. */
static std::vector<std::string> wrap_lines(const char *text, const sap_font *font, int width)
{
    std::vector<std::string> lines;
    size_t                   pos = 0, off, len;

    while(sap_text_wrap_next(text, font, width, &pos, &off, &len)) lines.emplace_back(text + off, len);

    return lines;
}

TEST(SapphireDrawWrap, FitsOnOneLine)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    sap_font             font = wrap_font(glyphs, bitmap);

    EXPECT_EQ(wrap_lines("abc", &font, 24), (std::vector<std::string>{"abc"}));
    EXPECT_EQ(wrap_lines("abc def", &font, 56), (std::vector<std::string>{"abc def"}));
}

TEST(SapphireDrawWrap, BreaksAtSpaces)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    sap_font             font = wrap_font(glyphs, bitmap);

    /* Eleven characters a line: the second word's last three characters do not fit. */
    EXPECT_EQ(wrap_lines("aaaa aaaa aaaa", &font, 88), (std::vector<std::string>{"aaaa aaaa", "aaaa"}));
}

/* The words that fit end where the line does, the space after them not fitting: the line keeps the last word. */
TEST(SapphireDrawWrap, KeepsTheLastWordWhenOnlyTheSpaceAfterItDoesNotFit)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    sap_font             font = wrap_font(glyphs, bitmap);

    EXPECT_EQ(wrap_lines("aaaa bbbbb ccc", &font, 80), (std::vector<std::string>{"aaaa bbbbb", "ccc"}));
}

TEST(SapphireDrawWrap, SplitsAWordWiderThanTheLine)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    sap_font             font = wrap_font(glyphs, bitmap);

    EXPECT_EQ(wrap_lines("abcdef", &font, 24), (std::vector<std::string>{"abc", "def"}));
}

TEST(SapphireDrawWrap, DropsLeadingSpacesOfWrappedLines)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    sap_font             font = wrap_font(glyphs, bitmap);

    EXPECT_EQ(wrap_lines("aa  bb", &font, 24), (std::vector<std::string>{"aa", "bb"}));
}

TEST(SapphireDrawWrap, EmptyTextGivesNoLines)
{
    std::vector<uint8_t> glyphs;
    sap_bitmap_font      bitmap;
    sap_font             font = wrap_font(glyphs, bitmap);

    EXPECT_TRUE(wrap_lines("", &font, 24).empty());
}

}  // namespace
