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
 * @file tools_tests.cpp
 * @brief Tests for the drawing tools (D466): the pattern's checkerboard, the stamp, the thick line,
 *        the flood fill, the shape fills, the Selection menu's operations and the text coverage
 *        plot, all on synthetic pictures built here.
 */

#include <cstdint>
#include <cstdlib>
#include <cstring>

#include <gtest/gtest.h>

#include "../../../apps/paint/tools.h"

namespace
{

/** A picture of @p w by @p h pixels, all index 0 (white), pixels malloc'd. */
pt_image make_image(int w, int h)
{
    pt_image img;
    img.width = w;
    img.height = h;
    img.planes = 4;
    img.pixel_w = 100;
    img.pixel_h = 100;
    img.pixels = (uint8_t *)calloc((size_t)w * h, 1);
    return img;
}

int px(pt_image &img, int x, int y)
{
    return img.pixels[(size_t)y * img.width + x] & 15;
}

} // namespace

TEST(ToolsTests, PatternPixelSolidIsForegroundEverywhere)
{
    pt_pattern pat = {3, 9, 0};
    EXPECT_EQ(pt_pattern_pixel(pat, 0, 0), 3);
    EXPECT_EQ(pt_pattern_pixel(pat, 5, 7), 3);
    EXPECT_EQ(pt_pattern_pixel(pat, 100, 200), 3);
}

TEST(ToolsTests, PatternPixelDitherIsACheckerboard)
{
    pt_pattern pat = {1, 0, 1};
    EXPECT_EQ(pt_pattern_pixel(pat, 0, 0), 1); /* x+y even: foreground */
    EXPECT_EQ(pt_pattern_pixel(pat, 1, 0), 0);
    EXPECT_EQ(pt_pattern_pixel(pat, 0, 1), 0);
    EXPECT_EQ(pt_pattern_pixel(pat, 1, 1), 1);
    EXPECT_EQ(pt_pattern_pixel(pat, 2, 2), 1);
    EXPECT_EQ(pt_pattern_pixel(pat, 3, 2), 0);
}

TEST(ToolsTests, PlotClipsToThePicture)
{
    pt_image img = make_image(4, 4);
    pt_pattern pat = {15, 15, 0};

    pt_plot(&img, -1, 0, pat, false);
    pt_plot(&img, 0, -1, pat, false);
    pt_plot(&img, 4, 0, pat, false);
    pt_plot(&img, 0, 4, pat, false);
    EXPECT_EQ(px(img, 0, 0), 0);

    pt_plot(&img, 3, 3, pat, false);
    EXPECT_EQ(px(img, 3, 3), 15);

    free(img.pixels);
}

TEST(ToolsTests, PlotTransparentSkipsTheDitherBackground)
{
    pt_image img = make_image(4, 4);
    pt_pattern pat = {15, 0, 1}; /* black foreground, white background */

    /* The picture starts white; a transparent dither plots only the foreground pixels. */
    for(int y = 0; y < 4; y++)
        for(int x = 0; x < 4; x++)
            pt_plot(&img, x, y, pat, true);

    EXPECT_EQ(px(img, 0, 0), 15);
    EXPECT_EQ(px(img, 1, 0), 0);
    EXPECT_EQ(px(img, 0, 1), 0);
    EXPECT_EQ(px(img, 1, 1), 15);

    /* Over a black pixel the background skip leaves it black. */
    pt_plot(&img, 1, 0, pat, true);
    EXPECT_EQ(px(img, 1, 0), 0);

    free(img.pixels);
}

TEST(ToolsTests, StampPaintsTheTipWithItsTopLeftAtThePoint)
{
    pt_image img = make_image(8, 8);
    pt_pattern pat = {15, 15, 0};

    pt_stamp(&img, 2, 3, 4, 2, pat, false);

    EXPECT_EQ(px(img, 2, 3), 15);
    EXPECT_EQ(px(img, 5, 4), 15);
    EXPECT_EQ(px(img, 1, 3), 0);
    EXPECT_EQ(px(img, 2, 2), 0);
    EXPECT_EQ(px(img, 6, 3), 0);
    EXPECT_EQ(px(img, 2, 5), 0);

    free(img.pixels);
}

TEST(ToolsTests, StampClipsAtThePictureEdge)
{
    pt_image img = make_image(4, 4);
    pt_pattern pat = {15, 15, 0};

    pt_stamp(&img, 3, 3, 4, 4, pat, false);

    EXPECT_EQ(px(img, 3, 3), 15);
    EXPECT_EQ(px(img, 0, 0), 0);

    free(img.pixels);
}

TEST(ToolsTests, StampLineLeavesNoGapsOnAFastDrag)
{
    pt_image img = make_image(16, 8);
    pt_pattern pat = {15, 15, 0};

    pt_stamp_line(&img, 1, 1, 12, 1, 3, 2, pat, false);

    for(int x = 1; x <= 14; x++)
    {
        EXPECT_EQ(px(img, x, 1), 15);
        EXPECT_EQ(px(img, x, 2), 15);
    }
    EXPECT_EQ(px(img, 1, 0), 0);
    EXPECT_EQ(px(img, 1, 3), 0);

    free(img.pixels);
}

TEST(ToolsTests, ThickLineWidthOneIsAPlainLine)
{
    pt_image img = make_image(8, 8);

    pt_thick_line(&img, 1, 1, 6, 1, 1, 15);
    for(int x = 1; x <= 6; x++)
        EXPECT_EQ(px(img, x, 1), 15);
    EXPECT_EQ(px(img, 1, 0), 0);
    EXPECT_EQ(px(img, 1, 2), 0);

    free(img.pixels);
}

TEST(ToolsTests, ThickLineWidthThreesAThreePixelBand)
{
    pt_image img = make_image(8, 8);

    pt_thick_line(&img, 1, 3, 6, 3, 3, 15);
    for(int x = 1; x <= 6; x++)
    {
        EXPECT_EQ(px(img, x, 2), 15);
        EXPECT_EQ(px(img, x, 3), 15);
        EXPECT_EQ(px(img, x, 4), 15);
    }
    EXPECT_EQ(px(img, 3, 1), 0);
    EXPECT_EQ(px(img, 3, 5), 0);

    free(img.pixels);
}

TEST(ToolsTests, ThickLineDiagonalStaysConnected)
{
    pt_image img = make_image(8, 8);

    pt_thick_line(&img, 0, 0, 7, 7, 1, 15);
    for(int i = 0; i < 8; i++)
        EXPECT_EQ(px(img, i, i), 15);

    free(img.pixels);
}

TEST(ToolsTests, FloodFillSpreadsOverTheContiguousRegionOnly)
{
    pt_image img = make_image(8, 8);
    pt_pattern pat = {15, 15, 0};

    /* A vertical barrier of index 5 down the middle. */
    for(int y = 0; y < 8; y++)
        img.pixels[(size_t)y * 8 + 4] = 5;

    pt_flood_fill(&img, 1, 1, pat, false);

    EXPECT_EQ(px(img, 0, 0), 15);
    EXPECT_EQ(px(img, 3, 7), 15);
    EXPECT_EQ(px(img, 4, 0), 5);  /* the barrier is untouched */
    EXPECT_EQ(px(img, 5, 0), 0);  /* the far side is untouched */
    EXPECT_EQ(px(img, 7, 7), 0);

    free(img.pixels);
}

TEST(ToolsTests, FloodFillPlotsThePatternCheckerboard)
{
    pt_image img = make_image(4, 4);
    pt_pattern pat = {15, 0, 1};

    pt_flood_fill(&img, 0, 0, pat, false);

    EXPECT_EQ(px(img, 0, 0), 15);
    EXPECT_EQ(px(img, 1, 0), 0);
    EXPECT_EQ(px(img, 0, 1), 0);
    EXPECT_EQ(px(img, 1, 1), 15);
    EXPECT_EQ(px(img, 3, 3), 15);

    free(img.pixels);
}

TEST(ToolsTests, FloodFillOutOfBoundsDoesNothing)
{
    pt_image img = make_image(4, 4);
    pt_pattern pat = {15, 15, 0};

    pt_flood_fill(&img, -1, 0, pat, false);
    pt_flood_fill(&img, 0, 4, pat, false);
    EXPECT_EQ(px(img, 0, 0), 0);

    free(img.pixels);
}

TEST(ToolsTests, FillRectNormalizesCornersAndClips)
{
    pt_image img = make_image(8, 8);
    pt_pattern pat = {15, 15, 0};

    pt_fill_rect(&img, 5, 6, 2, 3, pat, false); /* reversed corners */

    EXPECT_EQ(px(img, 2, 3), 15);
    EXPECT_EQ(px(img, 5, 6), 15);
    EXPECT_EQ(px(img, 1, 3), 0);
    EXPECT_EQ(px(img, 2, 2), 0);
    EXPECT_EQ(px(img, 6, 6), 0);

    pt_fill_rect(&img, -3, -3, 1, 1, pat, false); /* clipped */
    EXPECT_EQ(px(img, 0, 0), 15);
    EXPECT_EQ(px(img, 2, 2), 0);

    free(img.pixels);
}

TEST(ToolsTests, FillEllipseFillsTheCenterAndSparesTheBoxCorners)
{
    pt_image img = make_image(11, 11);
    pt_pattern pat = {15, 15, 0};

    pt_fill_ellipse(&img, 1, 1, 9, 9, pat, false);

    EXPECT_EQ(px(img, 5, 5), 15); /* the center */
    EXPECT_EQ(px(img, 5, 1), 15); /* the top of the ellipse */
    EXPECT_EQ(px(img, 1, 5), 15); /* the left */
    EXPECT_EQ(px(img, 1, 1), 0);  /* the box's corner is outside the ellipse */
    EXPECT_EQ(px(img, 9, 9), 0);
    EXPECT_EQ(px(img, 0, 5), 0);

    free(img.pixels);
}

TEST(ToolsTests, FillTriangleKeepsTheRightAngleAtTheFirstCorner)
{
    pt_image img = make_image(8, 8);
    pt_pattern pat = {15, 15, 0};

    pt_fill_triangle(&img, 1, 1, 6, 6, pat, false);

    EXPECT_EQ(px(img, 1, 1), 15); /* the right angle */
    EXPECT_EQ(px(img, 6, 1), 15); /* a leg's end */
    EXPECT_EQ(px(img, 1, 6), 15); /* the other leg's end */
    EXPECT_EQ(px(img, 6, 6), 0);  /* beyond the hypotenuse */
    EXPECT_EQ(px(img, 5, 5), 0);
    EXPECT_EQ(px(img, 2, 2), 15);

    free(img.pixels);
}

TEST(ToolsTests, FillPieFillsTheCornerAndSparesTheOpposite)
{
    pt_image img = make_image(8, 8);
    pt_pattern pat = {15, 15, 0};

    pt_fill_pie(&img, 1, 1, 6, 6, pat, false);

    EXPECT_EQ(px(img, 1, 1), 15); /* the corner */
    EXPECT_EQ(px(img, 6, 1), 15); /* the arc's ends */
    EXPECT_EQ(px(img, 1, 6), 15);
    EXPECT_EQ(px(img, 6, 6), 0); /* the opposite corner is outside the quarter */
    EXPECT_EQ(px(img, 2, 2), 15);

    free(img.pixels);
}

TEST(ToolsTests, FillPolygonFillsASimpleTriangle)
{
    pt_image img = make_image(8, 8);
    pt_pattern pat = {15, 15, 0};
    int xs[3] = {1, 6, 1};
    int ys[3] = {1, 1, 6};

    pt_fill_polygon(&img, xs, ys, 3, pat, false);

    EXPECT_EQ(px(img, 1, 1), 15);
    EXPECT_EQ(px(img, 3, 2), 15);
    EXPECT_EQ(px(img, 6, 6), 0);

    free(img.pixels);
}

TEST(ToolsTests, ClearRectPaintsWhiteAndClips)
{
    pt_image img = make_image(8, 8);
    memset(img.pixels, 15, 64);

    pt_clear_rect(&img, 2, 2, 5, 5);

    EXPECT_EQ(px(img, 2, 2), 0);
    EXPECT_EQ(px(img, 5, 5), 0);
    EXPECT_EQ(px(img, 1, 1), 15);
    EXPECT_EQ(px(img, 6, 6), 15);

    pt_clear_rect(&img, -2, -2, 1, 1);
    EXPECT_EQ(px(img, 0, 0), 0);
    EXPECT_EQ(px(img, 2, 2), 0);

    free(img.pixels);
}

TEST(ToolsTests, ComplementRectInvertsThePaletteIndex)
{
    pt_image img = make_image(4, 4);
    img.pixels[0] = 0;  /* white */
    img.pixels[1] = 15; /* black */
    img.pixels[2] = 2;  /* green */
    img.pixels[3] = 7;

    pt_complement_rect(&img, 0, 0, 3, 0);

    EXPECT_EQ(px(img, 0, 0), 15);
    EXPECT_EQ(px(img, 1, 0), 0);
    EXPECT_EQ(px(img, 2, 0), 13);
    EXPECT_EQ(px(img, 3, 0), 8);
    EXPECT_EQ(px(img, 0, 1), 0); /* outside the rectangle */

    free(img.pixels);
}

TEST(ToolsTests, FlipHMirrorsTheRectangleContent)
{
    pt_image img = make_image(6, 2);
    for(int x = 0; x < 6; x++)
        img.pixels[x] = (uint8_t)(x + 1);

    pt_flip_h(&img, 1, 0, 4, 0);

    EXPECT_EQ(px(img, 0, 0), 1); /* outside */
    EXPECT_EQ(px(img, 1, 0), 5);
    EXPECT_EQ(px(img, 2, 0), 4);
    EXPECT_EQ(px(img, 3, 0), 3);
    EXPECT_EQ(px(img, 4, 0), 2);
    EXPECT_EQ(px(img, 5, 0), 6); /* outside */

    free(img.pixels);
}

TEST(ToolsTests, FlipVMirrorsTheRectangleContent)
{
    pt_image img = make_image(2, 6);
    for(int y = 0; y < 6; y++)
        img.pixels[(size_t)y * 2] = (uint8_t)(y + 1);

    pt_flip_v(&img, 0, 1, 0, 4);

    EXPECT_EQ(px(img, 0, 0), 1); /* outside */
    EXPECT_EQ(px(img, 0, 1), 5);
    EXPECT_EQ(px(img, 0, 2), 4);
    EXPECT_EQ(px(img, 0, 3), 3);
    EXPECT_EQ(px(img, 0, 4), 2);
    EXPECT_EQ(px(img, 0, 5), 6); /* outside */

    free(img.pixels);
}

TEST(ToolsTests, FlipVHandlesAnEvenHeightWithoutTouchingTheMiddle)
{
    pt_image img = make_image(1, 4);
    for(int y = 0; y < 4; y++)
        img.pixels[y] = (uint8_t)(y + 1);

    pt_flip_v(&img, 0, 0, 0, 3);

    EXPECT_EQ(px(img, 0, 0), 4);
    EXPECT_EQ(px(img, 0, 1), 3);
    EXPECT_EQ(px(img, 0, 2), 2);
    EXPECT_EQ(px(img, 0, 3), 1);

    free(img.pixels);
}

TEST(ToolsTests, PlotCoveragePlotsHalfInkOrMore)
{
    pt_image img = make_image(4, 4);
    uint8_t cov[4] = {0, 127, 128, 255};

    pt_plot_coverage(&img, 0, 1, cov, 4, 1, 15);

    EXPECT_EQ(px(img, 0, 1), 0);  /* 0: no ink */
    EXPECT_EQ(px(img, 1, 1), 0);  /* 127: below half */
    EXPECT_EQ(px(img, 2, 1), 15); /* 128: half */
    EXPECT_EQ(px(img, 3, 1), 15); /* 255: all ink */

    uint8_t full[4] = {255, 255, 255, 255};
    pt_plot_coverage(&img, 3, 2, full, 4, 1, 15); /* clipped at the picture's edge */
    EXPECT_EQ(px(img, 3, 2), 15);
    EXPECT_EQ(px(img, 0, 2), 0);

    free(img.pixels);
}
TEST(ToolsTests, TiledPatternReadsTheTileWithWrap)
{
    /* A 16x16 tile whose pixel (x, y) is (x + y) & 15, tiled over the picture from (0, 0). */
    uint8_t    tile[256];
    pt_pattern pat = {0, 0, 0, tile};

    for(int y = 0; y < 16; y++)
        for(int x = 0; x < 16; x++)
            tile[y * 16 + x] = (uint8_t)((x + y) & 15);

    EXPECT_EQ(pt_pattern_pixel(pat, 0, 0), 0);
    EXPECT_EQ(pt_pattern_pixel(pat, 3, 5), 8);
    EXPECT_EQ(pt_pattern_pixel(pat, 16, 0), 0);  /* wraps: x = 16 is the tile's x = 0 */
    EXPECT_EQ(pt_pattern_pixel(pat, 17, 16), 1);
    EXPECT_EQ(pt_pattern_pixel(pat, -1, 0), 15); /* wraps backwards too */
}

TEST(ToolsTests, TransparentTileSkipsIndexZero)
{
    pt_image img = make_image(4, 4);
    uint8_t  tile[256];

    memset(img.pixels, 9, 16); /* a non-zero ground, so a skipped plot is observable */
    memset(tile, 7, sizeof tile);
    tile[0] = 0; /* the tile's (0, 0) is index 0 */

    pt_pattern pat = {0, 0, 0, tile};

    pt_plot(&img, 0, 0, pat, true);  /* index 0: skipped, the ground stays */
    pt_plot(&img, 1, 0, pat, true);  /* index 7: plotted */
    pt_plot(&img, 2, 0, pat, false); /* not transparent: index 7 plotted too */

    EXPECT_EQ(px(img, 0, 0), 9);
    EXPECT_EQ(px(img, 1, 0), 7);
    EXPECT_EQ(px(img, 2, 0), 7);

    free(img.pixels);
}