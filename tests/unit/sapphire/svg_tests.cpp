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
 * @file svg_tests.cpp
 * @brief Unit tests for the host's icon rendering (D344): svg.c's check of SVG data, gradients in both of SVG's
 * units, and every icon of apps/icons and of MAXVIEW's rasterized at the sizes MAXVIEW shows them.
 */

#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "svg.h"

namespace
{
    /** A picture svg.c rasterized, freed with it. */
    struct Picture
    {
        unsigned char *rgba = nullptr;
        int            size = 0;

        ~Picture() { free(rgba); }

        const unsigned char *at(int x, int y) const { return &rgba[((size_t)y * size + x) * 4]; }
    };

    bool rasterize(const std::string &svg, int size, Picture &picture)
    {
        picture.size = size;
        return sap_svg_rasterize(svg.data(), svg.size(), size, size, &picture.rgba);
    }

    /** A square filled with a gradient from black to white whose attributes are @p gradient. */
    std::string gradient_square(const std::string &gradient)
    {
        return "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"32\" height=\"32\" viewBox=\"0 0 32 32\"><defs><" +
               gradient +
               "><stop offset=\"0\" stop-color=\"#000000\"/><stop offset=\"1\" stop-color=\"#ffffff\"/></" +
               gradient.substr(0, gradient.find(' ')) +
               "></defs><rect x=\"0\" y=\"0\" width=\"32\" height=\"32\" fill=\"url(#g)\"/></svg>";
    }
} // namespace

TEST(SvgTest, RefusesScriptsAndExternalReferences)
{
    const std::string good = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"32\" height=\"32\"/>";
    const std::string bad  = "<svg width=\"32\" height=\"32\"><script>x</script></svg>";
    const std::string far  = "<svg width=\"32\" height=\"32\"><image href=\"http://example.com/a.png\"/></svg>";

    EXPECT_TRUE(sap_svg_validate(good.data(), good.size()));
    EXPECT_FALSE(sap_svg_validate(bad.data(), bad.size()));
    EXPECT_FALSE(sap_svg_validate(far.data(), far.size()));
    EXPECT_FALSE(sap_svg_validate(good.data(), 0));
}

TEST(SvgTest, LinearGradientInFractionsSpansTheShape)
{
    Picture picture;
    ASSERT_TRUE(rasterize(gradient_square("linearGradient id=\"g\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"1\""), 32, picture));

    EXPECT_LT(picture.at(16, 1)[0], 32);
    EXPECT_NEAR(picture.at(16, 16)[0], 128, 24);
    EXPECT_GT(picture.at(16, 30)[0], 223);
}

TEST(SvgTest, LinearGradientInPercentagesIsTheSame)
{
    Picture fractions, percentages;
    ASSERT_TRUE(rasterize(gradient_square("linearGradient id=\"g\" x1=\"0\" y1=\"0\" x2=\"1\" y2=\"0\""), 32, fractions));
    ASSERT_TRUE(rasterize(gradient_square("linearGradient id=\"g\" x1=\"0%\" y1=\"0%\" x2=\"100%\" y2=\"0%\""), 32,
                          percentages));

    for(int x = 0; x < 32; x++) EXPECT_EQ(fractions.at(x, 16)[0], percentages.at(x, 16)[0]) << "column " << x;

    EXPECT_LT(fractions.at(1, 16)[0], 32);
    EXPECT_GT(fractions.at(30, 16)[0], 223);
}

TEST(SvgTest, RadialGradientInFractionsSpansTheShape)
{
    Picture picture;
    ASSERT_TRUE(rasterize(gradient_square("radialGradient id=\"g\" cx=\"0.5\" cy=\"0.5\" r=\"0.5\""), 32, picture));

    EXPECT_LT(picture.at(16, 16)[0], 32);
    EXPECT_NEAR(picture.at(8, 16)[0], 128, 32);
    EXPECT_GT(picture.at(1, 16)[0], 223);
}

TEST(SvgTest, GradientInUserSpaceKeepsItsLengths)
{
    Picture picture;
    ASSERT_TRUE(rasterize(gradient_square("linearGradient id=\"g\" gradientUnits=\"userSpaceOnUse\" x1=\"0\" y1=\"0\" "
                                          "x2=\"0\" y2=\"16\""),
                          32, picture));

    EXPECT_NEAR(picture.at(16, 8)[0], 128, 24);
    EXPECT_GT(picture.at(16, 20)[0], 250);
}

/** Every icon of DOS64's programs is accepted and draws something, in colour, at 32 and at 48 pixels. */
TEST(SvgTest, EveryApplicationIconIsDrawnInColour)
{
    int icons = 0;

    for(const auto &entry : std::filesystem::directory_iterator(DOS64_ICONS_DIR))
    {
        if(entry.path().extension() != ".svg") continue;

        std::ifstream     file(entry.path(), std::ios::binary);
        std::stringstream text;
        text << file.rdbuf();
        const std::string svg = text.str();

        icons++;
        EXPECT_TRUE(sap_svg_validate(svg.data(), svg.size())) << entry.path();

        for(int size : {32, 48})
        {
            Picture picture;
            ASSERT_TRUE(rasterize(svg, size, picture)) << entry.path();

            int opaque = 0, coloured = 0;

            for(int i = 0; i < size * size; i++)
            {
                const unsigned char *p = &picture.rgba[(size_t)i * 4];
                if(p[3] < 128) continue;

                opaque++;

                int high = p[0] > p[1] ? p[0] : p[1], low = p[0] < p[1] ? p[0] : p[1];
                if(p[2] > high) high = p[2];
                if(p[2] < low) low = p[2];
                if(high - low > 64) coloured++;
            }

            EXPECT_GT(opaque, size * size / 5) << entry.path() << " at " << size;
            EXPECT_GT(coloured, size * size / 40) << entry.path() << " at " << size;
        }
    }

    EXPECT_GT(icons, 0);
}

/** Every icon of MAXVIEW's, the selected ones too, is accepted and draws something at 32 pixels. */
TEST(SvgTest, EveryMaxviewIconIsDrawn)
{
    int icons = 0;

    for(const auto &entry : std::filesystem::directory_iterator(DOS64_MAXVIEW_ICONS_DIR))
    {
        if(entry.path().extension() != ".svg") continue;

        std::ifstream     file(entry.path(), std::ios::binary);
        std::stringstream text;
        text << file.rdbuf();
        const std::string svg = text.str();

        icons++;
        EXPECT_TRUE(sap_svg_validate(svg.data(), svg.size())) << entry.path();

        Picture picture;
        ASSERT_TRUE(rasterize(svg, 32, picture)) << entry.path();

        int opaque = 0;
        for(int i = 0; i < 32 * 32; i++)
            if(picture.rgba[(size_t)i * 4 + 3] >= 128) opaque++;

        EXPECT_GT(opaque, 32 * 32 / 5) << entry.path();
    }

    EXPECT_EQ(icons, 78);
}