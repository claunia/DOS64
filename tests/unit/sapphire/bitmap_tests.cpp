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
 * @file bitmap_tests.cpp
 * @brief The host's bitmaps (bitmap.c): those in colour, of one colour and off the screen (D344, D402, D460), and
 *        the copy between two surfaces.
 */

#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <vector>

extern "C"
{
#include "bitmap.h"
}

static bool operator==(const sap_colour &a, const sap_colour &b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

namespace
{
/** A screen of 16 by 12 Sapphire pixels at a scale, in RGBA, grey at first. */
struct Screen
{
    int                  scale;
    std::vector<uint8_t> pixels;
    sap_surface          s;

    explicit Screen(int scale = 1) : scale(scale), pixels((size_t)16 * scale * 4 * 12 * scale, 0x55)
    {
        sap_surface_init(&s, pixels.data(), 16 * scale * 4, 16 * scale, 12 * scale, SAP_PIXEL_RGBA);
        sap_surface_set_scale(&s, scale);
    }

    sap_colour At(int x, int y) const { return host_surface_pixel(&s, x, y); }
};

const sap_colour grey = {0x55, 0x55, 0x55, 0xFF};
}  // namespace

TEST(HostBitmap, AnUploadedBitmapKeepsItsOwnCopyAndTakesTheColours)
{
    Screen screen;

    /* 8 by 2: the mask leaves the two right pixels of each row out; the image sets every other pixel. */
    uint8_t mask[2]  = {0xFC, 0xFC};
    uint8_t image[2] = {0xAA, 0x55};

    host_bitmap *b = host_bitmap_mono(8, 2, mask, image);
    ASSERT_NE(b, nullptr);
    EXPECT_EQ(b->kind, HOST_BITMAP_MONO);
    EXPECT_EQ(host_bitmap_mono(8, 2, mask, nullptr), nullptr);
    EXPECT_EQ(host_bitmap_mono(0, 2, mask, image), nullptr);

    /* The program's memory may change after the upload. */
    memset(mask, 0, sizeof(mask));
    memset(image, 0, sizeof(image));

    host_bitmap_draw(&screen.s, b, 2, 3, SAP_RED, SAP_BLUE);

    EXPECT_EQ(screen.At(2, 3), SAP_RED);
    EXPECT_EQ(screen.At(3, 3), SAP_BLUE);
    EXPECT_EQ(screen.At(2, 4), SAP_BLUE);
    EXPECT_EQ(screen.At(3, 4), SAP_RED);
    EXPECT_EQ(screen.At(8, 3), grey) << "outside the mask";
    EXPECT_EQ(screen.At(9, 4), grey);
    EXPECT_EQ(screen.At(1, 3), grey);

    /* A background without alpha leaves what is there. */
    host_bitmap_draw(&screen.s, b, 2, 8, SAP_RED, (sap_colour){0, 0, 0, 0});
    EXPECT_EQ(screen.At(2, 8), SAP_RED);
    EXPECT_EQ(screen.At(3, 8), grey);

    host_bitmap_free(b);
}

TEST(HostBitmap, AnUploadedBitmapWithoutAMaskDrawsEveryPixel)
{
    Screen screen;

    /* 12 pixels wide: two bytes a row. */
    const uint8_t image[2] = {0x80, 0x10};

    host_bitmap *b = host_bitmap_mono(12, 1, nullptr, image);
    ASSERT_NE(b, nullptr);

    host_bitmap_draw(&screen.s, b, 0, 0, SAP_WHITE, SAP_BLACK);

    EXPECT_EQ(screen.At(0, 0), SAP_WHITE);
    EXPECT_EQ(screen.At(1, 0), SAP_BLACK);
    EXPECT_EQ(screen.At(11, 0), SAP_WHITE);
    EXPECT_EQ(screen.At(12, 0), grey);

    host_bitmap_free(b);
}

TEST(HostBitmap, ABitmapInColourIsDrawnInItsColoursWhereItHasAlpha)
{
    Screen screen;

    uint8_t *rgba = (uint8_t *)calloc(2 * 2, 4);
    ASSERT_NE(rgba, nullptr);

    const uint8_t red[4] = {0xFF, 0, 0, 0xFF}, green[4] = {0, 0xFF, 0, 0xFF};
    memcpy(rgba, red, 4);          /* (0, 0) */
    memcpy(rgba + 12, green, 4);   /* (1, 1); the two others have no alpha */

    host_bitmap *b = host_bitmap_colour(2, 2, rgba);
    ASSERT_NE(b, nullptr);

    /* The colours given are for bitmaps of one colour. */
    host_bitmap_draw(&screen.s, b, 4, 4, SAP_BLUE, SAP_BLUE);

    EXPECT_EQ(screen.At(4, 4), (sap_colour{0xFF, 0, 0, 0xFF}));
    EXPECT_EQ(screen.At(5, 5), (sap_colour{0, 0xFF, 0, 0xFF}));
    EXPECT_EQ(screen.At(5, 4), grey);
    EXPECT_EQ(screen.At(4, 5), grey);

    /* Partly off the surface and outside the clip: nothing is written there. */
    sap_surface_clip(&screen.s, (sap_rect){0, 0, 1, 1});
    host_bitmap_draw(&screen.s, b, -1, -1, SAP_BLUE, SAP_BLUE);
    host_bitmap_draw(&screen.s, b, 8, 8, SAP_BLUE, SAP_BLUE);
    EXPECT_EQ(screen.At(0, 0), (sap_colour{0, 0xFF, 0, 0xFF}));
    EXPECT_EQ(screen.At(8, 8), grey);

    host_bitmap_free(b);

    /* The buffer is taken over even when no bitmap is made. */
    EXPECT_EQ(host_bitmap_colour(0, 2, (uint8_t *)malloc(16)), nullptr);
}

TEST(HostBitmap, ABitmapOffTheScreenIsBlackAndLikeTheScreen)
{
    Screen screen(2);
    screen.s.red_shift  = 16;
    screen.s.blue_shift = 0;

    host_bitmap *b = host_bitmap_offscreen(6, 4, &screen.s);
    ASSERT_NE(b, nullptr);
    ASSERT_NE(b->surface, nullptr);
    EXPECT_EQ(b->kind, HOST_BITMAP_OFFSCREEN);
    EXPECT_EQ(b->surface->width, 12);
    EXPECT_EQ(b->surface->height, 8);
    EXPECT_EQ(b->surface->scale, 2);
    EXPECT_EQ(b->surface->format, SAP_PIXEL_RGBA);
    EXPECT_EQ(b->surface->red_shift, 16);
    EXPECT_EQ(b->surface->blue_shift, 0);
    EXPECT_EQ(b->surface->clip.w, 6);
    EXPECT_EQ(b->surface->clip.h, 4);
    EXPECT_EQ(host_surface_pixel(b->surface, 0, 0), SAP_BLACK);
    EXPECT_EQ(host_surface_pixel(b->surface, 5, 3), SAP_BLACK);

    EXPECT_EQ(host_bitmap_offscreen(0, 4, &screen.s), nullptr);
    EXPECT_EQ(host_bitmap_offscreen(6, -1, &screen.s), nullptr);
    EXPECT_EQ(host_bitmap_offscreen(HOST_BITMAP_MAX + 1, 1, &screen.s), nullptr);
    EXPECT_EQ(host_bitmap_offscreen(6, 4, nullptr), nullptr);

    host_bitmap_free(b);
}

TEST(HostBitmap, WhatIsDrawnOffTheScreenIsCopiedToItDisplayPixelByDisplayPixel)
{
    Screen screen(2);

    host_bitmap *b = host_bitmap_offscreen(6, 4, &screen.s);
    ASSERT_NE(b, nullptr);

    /* Drawing in the bitmap is in its own coordinates and stays in it. */
    sap_draw_fill(b->surface, (sap_rect){0, 0, 6, 4}, SAP_RED);
    sap_draw_fill(b->surface, (sap_rect){4, 2, 10, 10}, SAP_GREEN);
    EXPECT_EQ(host_surface_pixel(b->surface, 5, 3), SAP_GREEN);
    EXPECT_EQ(screen.At(0, 0), grey);

    /* One display pixel of a Sapphire pixel, as a sharp line or outline text leaves: the copy keeps it. */
    uint32_t odd = 0xFF123456;
    memcpy((uint8_t *)b->surface->pixels + b->surface->pitch + 4, &odd, 4);   /* display (1, 1) */

    host_bitmap_draw(&screen.s, b, 3, 2, SAP_BLUE, SAP_BLUE);

    EXPECT_EQ(screen.At(3, 2), SAP_RED);
    EXPECT_EQ(screen.At(8, 5), SAP_GREEN);
    EXPECT_EQ(screen.At(2, 2), grey);
    EXPECT_EQ(screen.At(9, 5), grey);
    EXPECT_EQ(screen.At(3, 6), grey);
    EXPECT_EQ(memcmp(&screen.pixels[(size_t)(2 * 2 + 1) * screen.s.pitch + (3 * 2 + 1) * 4], &odd, 4), 0);

    host_bitmap_free(b);
}

TEST(HostSurfaceCopy, IsClippedToTheSourceAndToTheDestinationsClip)
{
    Screen screen;

    host_bitmap *b = host_bitmap_offscreen(4, 4, &screen.s);
    ASSERT_NE(b, nullptr);
    sap_draw_fill(b->surface, (sap_rect){0, 0, 4, 4}, SAP_RED);
    sap_draw_pixel(b->surface, 0, 0, SAP_GREEN);
    sap_draw_pixel(b->surface, 3, 3, SAP_BLUE);

    /* A rectangle beyond the source on every side lands where its part in the source belongs. */
    host_surface_copy(&screen.s, 0, 0, b->surface, (sap_rect){-2, -1, 20, 20});
    EXPECT_EQ(screen.At(2, 1), SAP_GREEN);
    EXPECT_EQ(screen.At(5, 4), SAP_BLUE);
    EXPECT_EQ(screen.At(1, 1), grey);
    EXPECT_EQ(screen.At(6, 4), grey);
    EXPECT_EQ(screen.At(5, 5), grey);

    /* Only what is in the clip is written, and the edge of the screen is the last of it. */
    sap_surface_clip(&screen.s, (sap_rect){10, 8, 2, 2});
    host_surface_copy(&screen.s, 8, 6, b->surface, (sap_rect){0, 0, 4, 4});
    EXPECT_EQ(screen.At(10, 8), SAP_RED);
    EXPECT_EQ(screen.At(11, 9), SAP_BLUE);
    EXPECT_EQ(screen.At(9, 8), grey);
    EXPECT_EQ(screen.At(8, 6), grey);

    sap_surface_unclip(&screen.s);
    host_surface_copy(&screen.s, 14, 10, b->surface, (sap_rect){0, 0, 4, 4});
    EXPECT_EQ(screen.At(14, 10), SAP_GREEN);
    EXPECT_EQ(screen.At(15, 11), SAP_RED);

    /* Nothing to copy, nothing done. */
    host_surface_copy(&screen.s, 0, 0, b->surface, (sap_rect){4, 0, 4, 4});
    host_surface_copy(&screen.s, 20, 20, b->surface, (sap_rect){0, 0, 4, 4});
    host_surface_copy(&screen.s, 0, 0, b->surface, (sap_rect){0, 0, 0, 0});
    EXPECT_EQ(screen.At(0, 0), grey);

    /* And from the screen into the bitmap. */
    host_surface_copy(b->surface, 0, 0, &screen.s, (sap_rect){14, 10, 2, 2});
    EXPECT_EQ(host_surface_pixel(b->surface, 0, 0), SAP_GREEN);
    EXPECT_EQ(host_surface_pixel(b->surface, 1, 1), SAP_RED);
    EXPECT_EQ(host_surface_pixel(b->surface, 3, 3), SAP_BLUE);

    host_bitmap_free(b);
}

TEST(HostSurfaceCopy, ScrollsASurfaceOverItselfBothWays)
{
    for(int scale = 1; scale <= 2; scale++)
    {
        Screen screen(scale);

        /* Every Sapphire pixel its own colour. */
        for(int y = 0; y < 12; y++)
            for(int x = 0; x < 16; x++) sap_draw_pixel(&screen.s, x, y, (sap_colour){(uint8_t)x, (uint8_t)y, 7, 0xFF});

        /* Down and right, the rows copied from the last. */
        host_surface_copy(&screen.s, 2, 1, &screen.s, (sap_rect){0, 0, 12, 10});
        EXPECT_EQ(screen.At(2, 1), (sap_colour{0, 0, 7, 0xFF})) << scale;
        EXPECT_EQ(screen.At(13, 10), (sap_colour{11, 9, 7, 0xFF})) << scale;
        EXPECT_EQ(screen.At(7, 6), (sap_colour{5, 5, 7, 0xFF})) << scale;
        EXPECT_EQ(screen.At(1, 5), (sap_colour{1, 5, 7, 0xFF})) << "left as it was";

        /* And back, from the first. */
        host_surface_copy(&screen.s, 0, 0, &screen.s, (sap_rect){2, 1, 12, 10});
        EXPECT_EQ(screen.At(0, 0), (sap_colour{0, 0, 7, 0xFF})) << scale;
        EXPECT_EQ(screen.At(11, 9), (sap_colour{11, 9, 7, 0xFF})) << scale;
        EXPECT_EQ(screen.At(5, 5), (sap_colour{5, 5, 7, 0xFF})) << scale;
    }
}

TEST(HostSurfaceCopy, BetweenSurfacesOfTwoFormatsGoesByColour)
{
    Screen screen;

    /* An indexed surface of 4 by 4 with a palette of two colours. */
    sap_colour palette[256] = {};
    palette[1] = SAP_RED;
    palette[2] = SAP_GREEN;

    uint8_t     indexed[16];
    sap_surface from;
    memset(indexed, 1, sizeof(indexed));
    indexed[5] = 2;   /* (1, 1) */
    sap_surface_init(&from, indexed, 4, 4, 4, SAP_PIXEL_INDEXED);
    from.palette = palette;

    host_surface_copy(&screen.s, 6, 6, &from, (sap_rect){0, 0, 4, 4});

    EXPECT_EQ(screen.At(6, 6), SAP_RED);
    EXPECT_EQ(screen.At(7, 7), SAP_GREEN);
    EXPECT_EQ(screen.At(9, 9), SAP_RED);
    EXPECT_EQ(screen.At(10, 10), grey);
    EXPECT_EQ(screen.s.clip.w, 16) << "the clip is as it was";

    EXPECT_EQ(host_surface_pixel(&from, 1, 1), SAP_GREEN);
    EXPECT_EQ(host_surface_pixel(&from, 4, 0), SAP_BLACK);
    EXPECT_EQ(host_surface_pixel(&from, -1, 0), SAP_BLACK);
}