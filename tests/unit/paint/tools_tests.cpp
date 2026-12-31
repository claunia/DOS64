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

/* A box of even width: the ellipse fills it from its first column to its last, and nothing beside it. */
TEST(ToolsTests, FillEllipseKeepsInsideABoxOfEvenWidth)
{
    pt_image img = make_image(12, 8);
    pt_pattern pat = {15, 15, 0};

    pt_fill_ellipse(&img, 2, 1, 9, 6, pat, false);

    EXPECT_EQ(px(img, 2, 3), 15);  /* its widest rows reach the box's first column */
    EXPECT_EQ(px(img, 9, 3), 15);  /* and its last */
    EXPECT_EQ(px(img, 1, 3), 0);
    EXPECT_EQ(px(img, 10, 3), 0);  /* never past it */

    free(img.pixels);
}

/* A drag one pixel wide makes a line one pixel wide. */
TEST(ToolsTests, FillEllipseOfOneColumnIsOneColumnWide)
{
    pt_image img = make_image(8, 8);
    pt_pattern pat = {15, 15, 0};

    pt_fill_ellipse(&img, 4, 1, 4, 6, pat, false);

    EXPECT_EQ(px(img, 4, 3), 15);
    EXPECT_EQ(px(img, 3, 3), 0);
    EXPECT_EQ(px(img, 5, 3), 0);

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
/* ----- The brush's tips and the crop (D469). */

TEST(ToolsTests, TipLargestSquareIsTheSolidDefault)
{
    pt_tip tip;
    pt_tip_make(&tip, PT_TIP_SQUARE, PT_TIP_SIZES - 1);

    EXPECT_EQ(tip.w, 14);
    EXPECT_EQ(tip.h, 12);

    for(int y = 0; y < tip.h; y++)
        for(int x = 0; x < tip.w; x++)
            EXPECT_TRUE(pt_tip_pixel(&tip, x, y)) << x << "," << y;
}

TEST(ToolsTests, TipSmallestSizesFollowTheOriginalDottedOrSolid)
{
    /* The original's smallest sizes are not all dotted: the bars are dotted, the diagonals are
     * one-pixel solid lines, the squares are solid rectangles, and only the round families are
     * dotted outlines (D472). */
    for(int size = 0; size < 2; size++)
    {
        pt_tip vbar, hbar, up, down, square, diamond, circle;
        pt_tip_make(&vbar, PT_TIP_VBAR, size);
        pt_tip_make(&hbar, PT_TIP_HBAR, size);
        pt_tip_make(&up, PT_TIP_DIAG_UP, size);
        pt_tip_make(&down, PT_TIP_DIAG_DOWN, size);
        pt_tip_make(&square, PT_TIP_SQUARE, size);
        pt_tip_make(&diamond, PT_TIP_DIAMOND, size);
        pt_tip_make(&circle, PT_TIP_CIRCLE, size);

        int vcount = 0, hcount = 0, ucount = 0, dcount = 0, scount = 0, kcount = 0, ccount = 0;

        for(int y = 0; y < vbar.h; y++)
            for(int x = 0; x < vbar.w; x++)
                if(pt_tip_pixel(&vbar, x, y))
                {
                    EXPECT_EQ(y % 2, 0) << "vbar size " << size << " at " << x << "," << y;
                    vcount++;
                }

        for(int y = 0; y < hbar.h; y++)
            for(int x = 0; x < hbar.w; x++)
                if(pt_tip_pixel(&hbar, x, y))
                {
                    EXPECT_EQ(x % 3, 0) << "hbar size " << size << " at " << x << "," << y;
                    hcount++;
                }

        for(int y = 0; y < up.h; y++)
            for(int x = 0; x < up.w; x++)
                if(pt_tip_pixel(&up, x, y)) ucount++;

        for(int y = 0; y < down.h; y++)
            for(int x = 0; x < down.w; x++)
                if(pt_tip_pixel(&down, x, y)) dcount++;

        for(int y = 0; y < square.h; y++)
            for(int x = 0; x < square.w; x++)
                if(pt_tip_pixel(&square, x, y)) scount++;

        for(int y = 0; y < diamond.h; y++)
            for(int x = 0; x < diamond.w; x++)
                if(pt_tip_pixel(&diamond, x, y))
                {
                    EXPECT_EQ((x + y) % 2, 0) << "diamond size " << size << " at " << x << "," << y;
                    kcount++;
                }

        for(int y = 0; y < circle.h; y++)
            for(int x = 0; x < circle.w; x++)
                if(pt_tip_pixel(&circle, x, y))
                {
                    EXPECT_EQ((x + y) % 2, 0) << "circle size " << size << " at " << x << "," << y;
                    ccount++;
                }

        EXPECT_EQ(vcount, (vbar.h + 1) / 2) << "vbar size " << size;
        EXPECT_EQ(hcount, (hbar.w + 2) / 3) << "hbar size " << size;
        EXPECT_EQ(ucount, up.w) << "diag up size " << size << " is a one-pixel line";
        EXPECT_EQ(dcount, down.w) << "diag down size " << size << " is a one-pixel line";
        EXPECT_EQ(scount, square.w * square.h) << "square size " << size << " is solid";
        EXPECT_GT(kcount, 0) << "diamond size " << size;
        EXPECT_GT(ccount, 0) << "circle size " << size;
    }
}

TEST(ToolsTests, TipCircleExcludesItsCorners)
{
    pt_tip tip;
    pt_tip_make(&tip, PT_TIP_CIRCLE, PT_TIP_SIZES - 1);

    EXPECT_FALSE(pt_tip_pixel(&tip, 0, 0));
    EXPECT_FALSE(pt_tip_pixel(&tip, tip.w - 1, tip.h - 1));
    EXPECT_TRUE(pt_tip_pixel(&tip, tip.w / 2, tip.h / 2));
    EXPECT_TRUE(pt_tip_pixel(&tip, tip.w / 2, 0));
}

TEST(ToolsTests, TipDiamondExcludesItsCorners)
{
    pt_tip tip;
    pt_tip_make(&tip, PT_TIP_DIAMOND, PT_TIP_SIZES - 1);

    EXPECT_FALSE(pt_tip_pixel(&tip, 0, 0));
    EXPECT_TRUE(pt_tip_pixel(&tip, tip.w / 2, tip.h / 2));
    EXPECT_TRUE(pt_tip_pixel(&tip, tip.w / 2, 0));
    EXPECT_TRUE(pt_tip_pixel(&tip, 0, tip.h / 2));
}

TEST(ToolsTests, TipDiagonalsFollowTheirSlope)
{
    pt_tip up, down;
    pt_tip_make(&up, PT_TIP_DIAG_UP, PT_TIP_SIZES - 1);
    pt_tip_make(&down, PT_TIP_DIAG_DOWN, PT_TIP_SIZES - 1);

    EXPECT_TRUE(pt_tip_pixel(&down, 0, 0));
    EXPECT_TRUE(pt_tip_pixel(&down, down.w - 1, down.h - 1));
    EXPECT_FALSE(pt_tip_pixel(&down, down.w - 1, 0));

    EXPECT_TRUE(pt_tip_pixel(&up, 0, up.h - 1));
    EXPECT_TRUE(pt_tip_pixel(&up, up.w - 1, 0));
    EXPECT_FALSE(pt_tip_pixel(&up, 0, 0));
}

TEST(ToolsTests, TipBarsAreSolidRectanglesOfTheirDimensions)
{
    pt_tip vbar, hbar;
    pt_tip_make(&vbar, PT_TIP_VBAR, PT_TIP_SIZES - 1);
    pt_tip_make(&hbar, PT_TIP_HBAR, PT_TIP_SIZES - 1);

    EXPECT_EQ(vbar.w, 2);
    EXPECT_EQ(vbar.h, 12);
    EXPECT_EQ(hbar.w, 14);
    EXPECT_EQ(hbar.h, 1);

    for(int y = 0; y < vbar.h; y++)
        for(int x = 0; x < vbar.w; x++)
            EXPECT_TRUE(pt_tip_pixel(&vbar, x, y));
}

TEST(ToolsTests, TipPixelIsFalseOutsideTheTip)
{
    pt_tip tip;
    pt_tip_make(&tip, PT_TIP_SQUARE, PT_TIP_SIZES - 1);

    EXPECT_FALSE(pt_tip_pixel(&tip, -1, 0));
    EXPECT_FALSE(pt_tip_pixel(&tip, 0, -1));
    EXPECT_FALSE(pt_tip_pixel(&tip, tip.w, 0));
    EXPECT_FALSE(pt_tip_pixel(&tip, 0, tip.h));
}

TEST(ToolsTests, StampTipPlotsOnlyTheTipsPixels)
{
    pt_image img = make_image(20, 20);
    pt_tip   tip;
    pt_tip_make(&tip, PT_TIP_DIAG_DOWN, PT_TIP_SIZES - 1);

    pt_pattern pat = {5, 5, 0};
    pt_stamp_tip(&img, 2, 3, &tip, pat, false);

    for(int y = 0; y < 20; y++)
        for(int x = 0; x < 20; x++)
        {
            bool in = x >= 2 && y >= 3 && pt_tip_pixel(&tip, x - 2, y - 3);
            EXPECT_EQ(px(img, x, y), in ? 5 : 0) << x << "," << y;
        }

    free(img.pixels);
}

TEST(ToolsTests, StampLineTipLeavesNoGaps)
{
    pt_image img = make_image(40, 40);
    pt_tip   tip;
    pt_tip_make(&tip, PT_TIP_SQUARE, PT_TIP_SIZES - 1); /* 14x12 solid */

    pt_pattern pat = {7, 7, 0};
    pt_stamp_line_tip(&img, 0, 0, 30, 0, &tip, pat, false);

    /* Every column from 0 to 30 + 13 is covered at the tip's middle row. */
    for(int x = 0; x <= 30 + 13; x++) EXPECT_EQ(px(img, x, 5), 7) << x;

    free(img.pixels);
}

TEST(ToolsTests, CropShrinksKeepingTheTopLeft)
{
    pt_image img = make_image(10, 10);

    for(int i = 0; i < 100; i++) img.pixels[i] = (uint8_t)(i & 15);

    ASSERT_EQ(pt_crop(&img, 4, 3), 0);
    EXPECT_EQ(img.width, 4);
    EXPECT_EQ(img.height, 3);
    EXPECT_EQ(img.planes, 4); /* the header's fields are kept */

    for(int y = 0; y < 3; y++)
        for(int x = 0; x < 4; x++)
            EXPECT_EQ(px(img, x, y), (y * 10 + x) & 15) << x << "," << y;

    free(img.pixels);
}

TEST(ToolsTests, CropGrowsPaddingWhite)
{
    pt_image img = make_image(3, 2);

    memset(img.pixels, 9, 6);

    ASSERT_EQ(pt_crop(&img, 5, 4), 0);
    EXPECT_EQ(img.width, 5);
    EXPECT_EQ(img.height, 4);

    for(int y = 0; y < 4; y++)
        for(int x = 0; x < 5; x++)
            EXPECT_EQ(px(img, x, y), (x < 3 && y < 2) ? 9 : 0) << x << "," << y;

    free(img.pixels);
}

TEST(ToolsTests, CropRejectsEmptySizes)
{
    pt_image img = make_image(3, 2);

    EXPECT_EQ(pt_crop(&img, 0, 2), -1);
    EXPECT_EQ(pt_crop(&img, 2, 0), -1);
    EXPECT_EQ(img.width, 3); /* unchanged */
    EXPECT_EQ(img.height, 2);

    free(img.pixels);
}
TEST(ToolsTests, SizeDimsWalkTheLadderOneRungAtATime)
{
    int w, h;

    /* Half <-> Full moves the height only; Quarter <-> Half the width only. */
    pt_size_dims(PT_MODE_FULL, PT_MODE_HALF, 480, 576, 640, 480, &w, &h);
    EXPECT_EQ(w, 480);
    EXPECT_EQ(h, 288);

    pt_size_dims(PT_MODE_HALF, PT_MODE_FULL, 480, 288, 640, 480, &w, &h);
    EXPECT_EQ(w, 480);
    EXPECT_EQ(h, 576);

    pt_size_dims(PT_MODE_HALF, PT_MODE_QUARTER, 480, 288, 640, 480, &w, &h);
    EXPECT_EQ(w, 240);
    EXPECT_EQ(h, 288);

    pt_size_dims(PT_MODE_QUARTER, PT_MODE_HALF, 240, 288, 640, 480, &w, &h);
    EXPECT_EQ(w, 480);
    EXPECT_EQ(h, 288);
}

TEST(ToolsTests, SizeDimsClickingWalksAllTheWayToTheOption)
{
    int w, h;

    /* One click on Full from Quarter doubles width and then height (D474). */
    pt_size_dims(PT_MODE_QUARTER, PT_MODE_FULL, 240, 288, 640, 480, &w, &h);
    EXPECT_EQ(w, 480);
    EXPECT_EQ(h, 576);

    /* One click on Quarter from Full halves height and then width. */
    pt_size_dims(PT_MODE_FULL, PT_MODE_QUARTER, 480, 576, 640, 480, &w, &h);
    EXPECT_EQ(w, 240);
    EXPECT_EQ(h, 288);

    /* Screen is reached through Full, and takes the desktop's size whatever the path. */
    pt_size_dims(PT_MODE_QUARTER, PT_MODE_SCREEN, 240, 288, 640, 480, &w, &h);
    EXPECT_EQ(w, 640);
    EXPECT_EQ(h, 480);

    pt_size_dims(PT_MODE_HALF, PT_MODE_SCREEN, 480, 288, 640, 480, &w, &h);
    EXPECT_EQ(w, 640);
    EXPECT_EQ(h, 480);
}

TEST(ToolsTests, SizeDimsScreenToFullTakesTheFullPageSize)
{
    int w, h;

    /* Screen -> Full is absolute: the Full page's 480x576, not the current dimensions. */
    pt_size_dims(PT_MODE_SCREEN, PT_MODE_FULL, 640, 480, 640, 480, &w, &h);
    EXPECT_EQ(w, 480);
    EXPECT_EQ(h, 576);

    /* Screen -> Half goes through the absolute Full page and then halves the height. */
    pt_size_dims(PT_MODE_SCREEN, PT_MODE_HALF, 640, 480, 640, 480, &w, &h);
    EXPECT_EQ(w, 480);
    EXPECT_EQ(h, 288);

    /* Screen -> Quarter walks all the way down. */
    pt_size_dims(PT_MODE_SCREEN, PT_MODE_QUARTER, 640, 480, 640, 480, &w, &h);
    EXPECT_EQ(w, 240);
    EXPECT_EQ(h, 288);
}

TEST(ToolsTests, SizeDimsOffLadderPicturesMoveRelatively)
{
    int w, h;

    /* A picture whose dimensions are not a mode's own still halves and doubles from what it
     * has, as GEM Paint's rung functions do. */
    pt_size_dims(PT_MODE_FULL, PT_MODE_HALF, 480, 450, 640, 480, &w, &h);
    EXPECT_EQ(w, 480);
    EXPECT_EQ(h, 225);

    pt_size_dims(PT_MODE_HALF, PT_MODE_FULL, 380, 285, 640, 480, &w, &h);
    EXPECT_EQ(w, 380);
    EXPECT_EQ(h, 570);
}

TEST(ToolsTests, SizeDimsClickingTheCurrentModeChangesNothing)
{
    int w, h;

    pt_size_dims(PT_MODE_FULL, PT_MODE_FULL, 480, 576, 640, 480, &w, &h);
    EXPECT_EQ(w, 480);
    EXPECT_EQ(h, 576);

    pt_size_dims(PT_MODE_SCREEN, PT_MODE_SCREEN, 640, 480, 640, 480, &w, &h);
    EXPECT_EQ(w, 640);
    EXPECT_EQ(h, 480);
}

TEST(ToolsTests, ModeForDimsFollowsTheOpenedPictureSize)
{
    /* Square pixels: the boundaries are the mode dimensions themselves. */
    EXPECT_EQ(pt_mode_for_dims(640, 480, 0, 0), PT_MODE_SCREEN);  /* wider than the Full page */
    EXPECT_EQ(pt_mode_for_dims(480, 576, 0, 0), PT_MODE_FULL);   /* taller than half a page */
    EXPECT_EQ(pt_mode_for_dims(480, 450, 0, 0), PT_MODE_FULL);
    EXPECT_EQ(pt_mode_for_dims(480, 288, 0, 0), PT_MODE_HALF);   /* half a page is not over it */
    EXPECT_EQ(pt_mode_for_dims(480, 200, 0, 0), PT_MODE_HALF);   /* wider than the Quarter page */
    EXPECT_EQ(pt_mode_for_dims(240, 288, 0, 0), PT_MODE_QUARTER);
    EXPECT_EQ(pt_mode_for_dims(200, 100, 0, 0), PT_MODE_QUARTER);

    /* The file's pixel aspect counts: 450 rows of 165x200 pixels are physically 545 square
     * rows, over half a page. */
    EXPECT_EQ(pt_mode_for_dims(480, 450, 165, 200), PT_MODE_FULL);
    EXPECT_EQ(pt_mode_for_dims(480, 200, 200, 165), PT_MODE_HALF); /* physically 165 rows */
}

TEST(ToolsTests, PictureBytesPackFourPlanesSixteenToTheWord)
{
    /* ceil(w/16) words a row, two bytes each, four planes. */
    EXPECT_EQ(pt_picture_bytes(240, 288), 34560u);  /* the quarter page itself */
    EXPECT_EQ(pt_picture_bytes(480, 288), 69120u);
    EXPECT_EQ(pt_picture_bytes(480, 576), 138240u); /* the Full page */
    EXPECT_EQ(pt_picture_bytes(640, 480), 153600u);
    EXPECT_EQ(pt_picture_bytes(17, 16), 256u);      /* two words a row, not one */
    EXPECT_EQ(pt_picture_bytes(1, 1), 8u);
    EXPECT_EQ(pt_picture_bytes(0, 100), 0u);
    EXPECT_EQ(pt_picture_bytes(100, 0), 0u);
}

TEST(ToolsTests, QuarterPagesRoundUp)
{
    /* The mode sizes are whole quarter pages; anything between rounds up. */
    EXPECT_EQ(pt_quarter_pages(240, 288), 1u);
    EXPECT_EQ(pt_quarter_pages(480, 288), 2u);
    EXPECT_EQ(pt_quarter_pages(480, 576), 4u);
    EXPECT_EQ(pt_quarter_pages(640, 480), 5u);  /* 4.44 pages */
    EXPECT_EQ(pt_quarter_pages(380, 285), 2u);   /* the New dialog's first prefill */
    EXPECT_EQ(pt_quarter_pages(1, 1), 1u);
    EXPECT_EQ(pt_quarter_pages(0, 0), 0u);
}

TEST(ToolsTests, RoundRectRoundsTheCorners)
{
    /* A 20x20 box with radius 5 (D480): the corner pixels are cut, the top row starts the radius
     * in from the side, and the middle rows span the full width. Radius 0 is the plain rectangle. */
    pt_image   img = make_image(24, 24);
    pt_pattern pat = {7, 0, 0};

    pt_fill_round_rect(&img, 2, 2, 21, 21, 5, pat, false);

    EXPECT_EQ(px(img, 2, 2), 0);  /* the corner itself is cut */
    EXPECT_EQ(px(img, 6, 2), 0);
    EXPECT_EQ(px(img, 7, 2), 7); /* the top row starts the radius in */
    EXPECT_EQ(px(img, 2, 12), 7); /* the middle rows span the full width */
    EXPECT_EQ(px(img, 21, 21), 0); /* the far corner is cut too */
    EXPECT_EQ(px(img, 16, 21), 7);

    pt_image sq = make_image(24, 24);
    pt_fill_round_rect(&sq, 2, 2, 21, 21, 0, pat, false);
    EXPECT_EQ(px(sq, 2, 2), 7); /* radius 0 is the plain rectangle */
    EXPECT_EQ(px(sq, 21, 21), 7);
}

TEST(ToolsTests, SizedTipStampScalesTheTip)
{
    /* The slider's mark size for the brush and the eraser (D480): the tip's bounding box becomes
     * size by size, top left anchored. */
    pt_tip     tip;
    pt_pattern pat = {7, 0, 0};

    pt_tip_make(&tip, PT_TIP_SQUARE, PT_TIP_SIZES - 1); /* the solid 14x12 square */

    pt_image img = make_image(20, 20);
    pt_stamp_tip_sized(&img, 3, 3, &tip, 4, pat, false);
    for(int y = 3; y < 7; y++)
        for(int x = 3; x < 7; x++)
            EXPECT_EQ(px(img, x, y), 7) << "at " << x << "," << y;
    EXPECT_EQ(px(img, 2, 3), 0);
    EXPECT_EQ(px(img, 7, 3), 0);
    EXPECT_EQ(px(img, 3, 7), 0);

    /* Size 1 still plots the tip's middle pixel. */
    pt_image one = make_image(20, 20);
    pt_stamp_tip_sized(&one, 5, 5, &tip, 1, pat, false);
    EXPECT_EQ(px(one, 5, 5), 7);
    EXPECT_EQ(px(one, 4, 5), 0);
    EXPECT_EQ(px(one, 5, 4), 0);

    /* Size 28 upscales the 14x12 tip to a 28x28 block. */
    pt_image big = make_image(40, 40);
    pt_stamp_tip_sized(&big, 2, 2, &tip, 28, pat, false);
    EXPECT_EQ(px(big, 2, 2), 7);
    EXPECT_EQ(px(big, 29, 29), 7);
    EXPECT_EQ(px(big, 30, 2), 0);
    EXPECT_EQ(px(big, 2, 30), 0);
}

TEST(ToolsTests, ArchedTriangleBulgesOutward)
{
    /* The arched triangle through (10,10), (50,10), (30,40) (D480): the top side bulges up, away
     * from the third point, so points above the straight edge are inside the shape. */
    pt_image   img = make_image(64, 64);
    pt_pattern pat = {7, 0, 0};

    pt_fill_arched_triangle(&img, 10, 10, 50, 10, 30, 40, pat, false);

    EXPECT_EQ(px(img, 30, 20), 7); /* the middle is filled */
    EXPECT_EQ(px(img, 30, 10), 7); /* on the straight top edge's line */
    EXPECT_EQ(px(img, 30, 8), 7);  /* above the straight edge, inside the bulge */
    EXPECT_EQ(px(img, 30, 2), 7);  /* well into the bulge */
    EXPECT_EQ(px(img, 5, 5), 0);   /* outside, left of the first point */
    EXPECT_EQ(px(img, 30, 45), 0); /* below the bottom point */
    EXPECT_EQ(px(img, 60, 20), 0); /* outside, right of the bulged side (which reaches x ~ 55) */
}

TEST(ToolsTests, ThickLineScalesWithWidth)
{
    /* The pencil's stroke thickness is the slider's mark size (D480). */
    pt_image img = make_image(30, 30);

    pt_thick_line(&img, 5, 15, 25, 15, 5, 9);

    for(int y = 13; y <= 17; y++)
        EXPECT_EQ(px(img, 15, y), 9) << "row " << y;
    EXPECT_EQ(px(img, 15, 12), 0);
    EXPECT_EQ(px(img, 15, 18), 0);
    EXPECT_EQ(px(img, 2, 15), 0); /* the square brush's left edge is at x = 5 - 2 */
}