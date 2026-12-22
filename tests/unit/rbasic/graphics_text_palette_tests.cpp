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
 * @file graphics_text_palette_tests.cpp
 * @brief PALETTE and PALETTE USING in SCREEN 0.
 *
 * The values are what qbasic/PALTEXT.BAS and PALTEXT2.BAS found on QBasic 1.1, which read the VGA's attribute
 * controller after each statement: in SCREEN 0, PALETTE sets the attribute controller's 16 registers to EGA colours, 0
 * to 63.
 */

#include <gtest/gtest.h>

#include "graphics_scene.h"

namespace
{

/** The attribute controller's registers of a VGA's text mode, as QBasic leaves them. */
const int32_t text_default[16] = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x14, 0x07,
                                  0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F};

void ExpectPalette(const rbg_screen *s, const int32_t (&want)[16], const char *what)
{
    for(int i = 0; i < 16; i++) EXPECT_EQ(s->palette[i], want[i]) << what << ", attribute " << i;
}

}  // namespace

TEST(RbasicGraphicsTextPalette, PaletteInScreen0)
{
    rbg_screen s;
    rbg_init(&s);
    ExpectPalette(&s, text_default, "SCREEN 0");

    const struct
    {
        long attribute, color;
        int  err;
    } statements[] = {
        { 1,         4, 0},
        { 1,        63, 0},
        { 1,        64, 5},
        {15,         0, 0},
        {16,         0, 5},
        {-1,         0, 5},
        { 0,        -1, 0},
        { 1,        -2, 5},
        { 2,       255, 5},
        { 2, 0x3F3F3FL, 5},
        { 0,         1, 0},
    };

    for(const auto &p : statements)
        EXPECT_EQ(rbg_palette(&s, p.attribute, p.color), p.err) << "PALETTE " << p.attribute << ", " << p.color;
    const int32_t after[16] = {0x01, 0x3F, 0x02, 0x03, 0x04, 0x05, 0x14, 0x07,
                               0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x00};
    ExpectPalette(&s, after, "after the PALETTEs");

    /* What the display shows: the EGA's colours, rgbRGB. */
    EXPECT_EQ(rbg_rgb(&s, 0, false), 0x0000AAu);
    EXPECT_EQ(rbg_rgb(&s, 1, false), 0xFFFFFFu);
    EXPECT_EQ(rbg_rgb(&s, 6, false), 0xAA5500u);
    EXPECT_EQ(rbg_rgb(&s, 15, false), 0x000000u);
    EXPECT_EQ(rbg_rgb(&s, 16, false), 0u);

    EXPECT_EQ(rbg_palette_reset(&s), 0);
    ExpectPalette(&s, text_default, "PALETTE");
    EXPECT_EQ(rbg_rgb(&s, 8, false), 0x555555u);
    rbg_free(&s);
}

TEST(RbasicGraphicsTextPalette, PaletteUsingInScreen0)
{
    rbg_screen s;
    rbg_init(&s);
    int32_t p[16], pl[16];
    for(int i = 0; i < 16; i++)
    {
        p[i]  = (i * 3 + 1) % 64;
        pl[i] = (i * 5 + 2) % 64;
    }
    p[3] = -1;

    ASSERT_EQ(rbg_palette_using(&s, p, 16), 0);
    const int32_t using_p[16] = {0x01, 0x04, 0x07, 0x03, 0x0D, 0x10, 0x13, 0x16,
                                 0x19, 0x1C, 0x1F, 0x22, 0x25, 0x28, 0x2B, 0x2E};
    ExpectPalette(&s, using_p, "PALETTE USING P(0)");
    ASSERT_EQ(rbg_palette_using(&s, pl, 16), 0);
    const int32_t using_pl[16] = {0x02, 0x07, 0x0C, 0x11, 0x16, 0x1B, 0x20, 0x25,
                                  0x2A, 0x2F, 0x34, 0x39, 0x3E, 0x03, 0x08, 0x0D};
    ExpectPalette(&s, using_pl, "PALETTE USING PL&(0)");

    /* Too few elements (an array of 11, or 16 from the sixth on), or one colour too big: nothing changes. */
    rbg_palette_reset(&s);
    EXPECT_EQ(rbg_palette_using(&s, p, 11), 5);
    EXPECT_EQ(rbg_palette_using(&s, p + 5, 11), 5);
    p[7] = 64;
    EXPECT_EQ(rbg_palette_using(&s, p, 16), 5);
    ExpectPalette(&s, text_default, "after the failed PALETTE USINGs");
    rbg_free(&s);
}

TEST(RbasicGraphicsTextPalette, ScreenChangesResetIt)
{
    rbg_screen s;
    rbg_init(&s);

    /* SCREEN 0 in SCREEN 0 keeps the palette; SCREEN 12 and back to 0 resets it. */
    ASSERT_EQ(rbg_palette(&s, 2, 9), 0);
    ASSERT_EQ(rbg_screen_set(&s, 0, -1, -1), 0);
    EXPECT_EQ(s.palette[2], 9);
    ASSERT_EQ(rbg_screen_set(&s, 12, -1, -1), 0);
    ASSERT_EQ(rbg_screen_set(&s, 0, -1, -1), 0);
    ExpectPalette(&s, text_default, "SCREEN 12: SCREEN 0");
    rbg_free(&s);
}