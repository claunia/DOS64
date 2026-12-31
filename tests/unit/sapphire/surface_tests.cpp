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
 * @file surface_tests.cpp
 * @brief The bindings' surfaces (D460): a drawing call on the screen's surface goes straight to the host, and one
 *        on a bitmap's tells the host of it for that call alone.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

extern "C"
{
#include <sapphire/sapphire.h>
}

namespace
{
/** What the host was asked, in order. */
std::vector<std::string> g_log;

int g_screen, g_bitmap_surface, g_bitmap;

sap_surface *const screen  = (sap_surface *)&g_screen;
sap_surface *const surface = (sap_surface *)&g_bitmap_surface;

std::string name_of(const sap_surface *s) { return s == screen ? "screen" : s == surface ? "bitmap" : s ? "?" : "NULL"; }

sap_surface *draw_screen(void *) { return screen; }
void draw_target(void *, sap_surface *s) { g_log.push_back("target " + name_of(s)); }
void draw_fill(void *, sap_rect, sap_colour) { g_log.push_back("fill"); }
void draw_clip(void *, sap_rect) { g_log.push_back("clip"); }
void draw_line(void *, int, int, int, int, sap_colour) { g_log.push_back("line"); }

void draw_line_styled(void *, int, int, int, int, sap_colour, int style, int width)
{
    g_log.push_back("line " + std::to_string(style) + " " + std::to_string(width));
}
void draw_copy(void *, int, int, sap_rect) { g_log.push_back("copy"); }
void draw_flush(void *, sap_rect) { g_log.push_back("flush"); }

void draw_copy_between(void *, sap_surface *to, int, int, sap_surface *from, sap_rect)
{
    g_log.push_back("copy " + name_of(from) + " to " + name_of(to));
}

int draw_text(void *, sap_font *, int x, int, const char *, size_t length, sap_colour, sap_colour)
{
    g_log.push_back("text");
    return x + (int)length;
}

sap_colour draw_get_pixel(void *, int, int)
{
    g_log.push_back("get_pixel");
    return {1, 2, 3, 4};
}

int draw_svg(void *, const char *, int, int, int, int, int)
{
    g_log.push_back("svg");
    return -1;
}

sap_save *draw_save(void *, sap_rect)
{
    g_log.push_back("save");
    return (sap_save *)&g_log;
}

sap_surface *draw_bitmap_surface(void *, sap_bitmap *b) { return b == (sap_bitmap *)&g_bitmap ? surface : nullptr; }

class Surfaces : public ::testing::Test
{
  protected:
    sap_host_api api = {};
    sap_handle  *h   = nullptr;

    void SetUp() override
    {
        g_log.clear();

        api.draw_screen         = draw_screen;
        api.draw_target         = draw_target;
        api.draw_fill           = draw_fill;
        api.draw_clip           = draw_clip;
        api.draw_line           = draw_line;
        api.draw_line_styled    = draw_line_styled;
        api.draw_copy           = draw_copy;
        api.draw_copy_between   = draw_copy_between;
        api.draw_flush          = draw_flush;
        api.draw_text           = draw_text;
        api.draw_get_pixel      = draw_get_pixel;
        api.draw_svg            = draw_svg;
        api.draw_save           = draw_save;
        api.draw_bitmap_surface = draw_bitmap_surface;

        h = sap_init(&api);
        ASSERT_NE(h, nullptr);
    }

    void TearDown() override { sap_exit(h); }
};
}  // namespace

TEST_F(Surfaces, DrawingOnTheScreenTellsTheHostOfNoTarget)
{
    sap_draw_fill(h, sap_draw_screen(h), {0, 0, 1, 1}, SAP_RED);
    sap_draw_fill(h, nullptr, {0, 0, 1, 1}, SAP_RED);
    sap_draw_clip(h, screen, {0, 0, 1, 1});
    sap_draw_flush(h, {0, 0, 1, 1});

    EXPECT_EQ(g_log, (std::vector<std::string>{"fill", "fill", "clip", "flush"}));
}

TEST_F(Surfaces, DrawingOnABitmapSetsTheTargetAroundTheCallAlone)
{
    sap_surface *s = sap_draw_bitmap_surface(h, (sap_bitmap *)&g_bitmap);
    ASSERT_EQ(s, surface);
    EXPECT_EQ(sap_draw_bitmap_surface(h, (sap_bitmap *)&g_screen), nullptr);

    sap_draw_fill(h, s, {0, 0, 1, 1}, SAP_RED);
    sap_draw_fill(h, screen, {0, 0, 1, 1}, SAP_RED);

    EXPECT_EQ(g_log, (std::vector<std::string>{"target bitmap", "fill", "target NULL", "fill"}));
}

TEST_F(Surfaces, TheCallsThatReturnAValueKeepItAndPutTheScreenBack)
{
    EXPECT_EQ(sap_draw_text(h, surface, nullptr, 10, 0, "abc", 3, SAP_BLACK, SAP_WHITE), 13);
    EXPECT_EQ(sap_draw_get_pixel(h, surface, 0, 0).b, 3);
    EXPECT_EQ(sap_draw_svg(h, surface, "<svg/>", 6, 0, 0, 8, 8), -1);
    EXPECT_NE(sap_draw_save(h, surface, {0, 0, 1, 1}), nullptr);

    EXPECT_EQ(g_log, (std::vector<std::string>{"target bitmap", "text", "target NULL", "target bitmap", "get_pixel",
                                               "target NULL", "target bitmap", "svg", "target NULL",
                                               "target bitmap", "save", "target NULL"}));
}

TEST_F(Surfaces, AStyledLineIsAPlainOneOnAHostWithoutThem)
{
    sap_draw_line_styled(h, screen, 0, 0, 9, 9, SAP_RED, SAP_LINE_DOTTED, 3);
    sap_draw_line_styled(h, surface, 0, 0, 9, 9, SAP_RED, SAP_LINE_SOLID, 8);

    api.draw_line_styled = nullptr;
    sap_draw_line_styled(h, surface, 0, 0, 9, 9, SAP_RED, SAP_LINE_DOTTED, 3);

    EXPECT_EQ(g_log, (std::vector<std::string>{"line 1 3", "target bitmap", "line 0 8", "target NULL",
                                               "target bitmap", "line", "target NULL"}));
}

TEST_F(Surfaces, ACopyNamesItsTwoSurfaces)
{
    sap_draw_copy(h, screen, 0, 0, surface, {0, 0, 4, 4});
    sap_draw_copy(h, surface, 0, 0, screen, {0, 0, 4, 4});
    sap_draw_copy(h, screen, 0, 8, screen, {0, 0, 4, 4});

    EXPECT_EQ(g_log, (std::vector<std::string>{"copy bitmap to screen", "copy screen to bitmap",
                                               "copy screen to screen"}));
}

TEST_F(Surfaces, AHostWithoutSurfacesDrawsOnTheScreenAsBefore)
{
    api.draw_target         = nullptr;
    api.draw_copy_between   = nullptr;
    api.draw_bitmap_surface = nullptr;

    EXPECT_EQ(sap_draw_bitmap_surface(h, (sap_bitmap *)&g_bitmap), nullptr);

    sap_draw_fill(h, surface, {0, 0, 1, 1}, SAP_RED);
    sap_draw_copy(h, screen, 0, 0, surface, {0, 0, 4, 4});

    EXPECT_EQ(g_log, (std::vector<std::string>{"fill", "copy"}));
}

namespace
{
/** The pixels a round box's outline and its pattern fill took, on a grid of 40 by 30. */
char g_grid[30][40];

void grid_set(int x, int y, char c)
{
    if(x >= 0 && y >= 0 && x < 40 && y < 30 && g_grid[y][x] != 'o') g_grid[y][x] = c;
}

void grid_pixel(void *, int x, int y, sap_colour) { grid_set(x, y, 'o'); }

void grid_hline(void *, int x, int y, int w, sap_colour)
{
    for(int i = 0; i < w; i++) grid_set(x + i, y, 'o');
}

void grid_vline(void *, int x, int y, int h, sap_colour)
{
    for(int i = 0; i < h; i++) grid_set(x, y + i, 'o');
}

void grid_fill(void *, sap_rect r, const sap_pattern *, sap_colour, sap_colour)
{
    for(int y = r.y; y < r.y + r.h; y++)
        for(int x = r.x; x < r.x + r.w; x++) grid_set(x, y, 'f');
}
}  // namespace

/* The pattern fill of a round box keeps inside the outline it is paired with, on every row. */
TEST_F(Surfaces, ARoundBoxsFillKeepsInsideItsOutline)
{
    api.draw_pixel        = grid_pixel;
    api.draw_hline        = grid_hline;
    api.draw_vline        = grid_vline;
    api.draw_pattern_fill = grid_fill;

    sap_pattern pattern = {};
    sap_rect    r       = {5, 4, 22, 16};

    for(int radius = 1; radius <= 8; radius++)
    {
        std::memset(g_grid, '.', sizeof(g_grid));

        sap_draw_round_box_outline(h, screen, r, radius, {0, 0, 0, 255});
        sap_draw_pattern_round_box(h, screen, r, radius, &pattern, {0, 0, 0, 255}, {255, 255, 255, 255});

        for(int y = 0; y < 30; y++)
        {
            int first = -1, last = -1;

            for(int x = 0; x < 40; x++)
                if(g_grid[y][x] == 'o')
                {
                    if(first < 0) first = x;
                    last = x;
                }

            for(int x = 0; x < 40; x++)
                if(g_grid[y][x] == 'f')
                    EXPECT_TRUE(first >= 0 && x > first && x < last) << "radius " << radius << " at " << x << "," << y;
        }
    }
}
