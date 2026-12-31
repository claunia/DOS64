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
 * @file alert_tests.cpp
 * @brief Unit tests for the host's alert layout (D402): alert.c's word wrap and measurement against a
 * fake measurer, and the icon drawn on a test surface with a constructed bitmap font.
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "alert.h"
#include "alert_draw.h"

namespace
{

/* A measurer of 8 pixels a character, whatever the character. */
int measure8(void *ctx, const char *text, size_t len)
{
    (void)ctx;
    (void)text;
    return (int)len * 8;
}

/* A measurer that gives 'W' 16 pixels and every other character 8, to check the wrap uses the measure. */
int measure_wide_w(void *ctx, const char *text, size_t len)
{
    (void)ctx;
    int w = 0;

    for(size_t i = 0; i < len; i++) w += text[i] == 'W' ? 16 : 8;

    return w;
}

std::string line_text(const char *text, const alert_line &l)
{
    return std::string(text + l.off, l.len);
}

TEST(AlertWrap, EmptyTextGivesNoLines)
{
    alert_line lines[ALERT_MAX_LINES];

    EXPECT_EQ(alert_wrap("", measure8, nullptr, 80, ALERT_MAX_LINES, lines), 0);
    EXPECT_EQ(alert_wrap(nullptr, measure8, nullptr, 80, ALERT_MAX_LINES, lines), 0);
}

TEST(AlertWrap, ShortTextFitsOnOneLine)
{
    alert_line lines[ALERT_MAX_LINES];
    const char text[] = "Hello";

    ASSERT_EQ(alert_wrap(text, measure8, nullptr, 80, ALERT_MAX_LINES, lines), 1);
    EXPECT_EQ(line_text(text, lines[0]), "Hello");
    EXPECT_EQ(lines[0].more, 0);
}

TEST(AlertWrap, ExplicitNewlinesMakeLines)
{
    alert_line lines[ALERT_MAX_LINES];
    const char text[] = "a\nbb\n\nccc";

    ASSERT_EQ(alert_wrap(text, measure8, nullptr, 80, ALERT_MAX_LINES, lines), 4);
    EXPECT_EQ(line_text(text, lines[0]), "a");
    EXPECT_EQ(line_text(text, lines[1]), "bb");
    EXPECT_EQ(line_text(text, lines[2]), "");
    EXPECT_EQ(line_text(text, lines[3]), "ccc");
}

/* The words that fit end just before a space: the line keeps the last of them. */
TEST(AlertWrap, WordsEndingWhereTheWidthDoesKeepTheirLastWord)
{
    alert_line lines[ALERT_MAX_LINES];
    const char text[] = "aaaa bbbbb ccc"; /* "aaaa bbbbb" is 10 characters, 80 pixels, the maximum */

    ASSERT_EQ(alert_wrap(text, measure8, nullptr, 80, ALERT_MAX_LINES, lines), 2);
    EXPECT_EQ(line_text(text, lines[0]), "aaaa bbbbb");
    EXPECT_EQ(line_text(text, lines[1]), "ccc");
}

TEST(AlertWrap, LongSegmentWrapsAtSpaces)
{
    alert_line lines[ALERT_MAX_LINES];
    const char text[] = "aaa bbb ccc ddd"; /* 15 characters, 120 pixels; the maximum is 80 (10 characters) */

    ASSERT_EQ(alert_wrap(text, measure8, nullptr, 80, ALERT_MAX_LINES, lines), 2);
    EXPECT_EQ(line_text(text, lines[0]), "aaa bbb");
    EXPECT_EQ(line_text(text, lines[1]), "ccc ddd");
    EXPECT_EQ(lines[0].more, 0);
    EXPECT_EQ(lines[1].more, 0);
}

TEST(AlertWrap, EveryLineFitsTheMaximum)
{
    alert_line lines[ALERT_MAX_LINES];
    const char text[] = "one two three four five six seven eight nine ten";

    int count = alert_wrap(text, measure8, nullptr, 40, ALERT_MAX_LINES, lines);

    ASSERT_GT(count, 1);

    for(int i = 0; i < count; i++)
    {
        EXPECT_LE(measure8(nullptr, text + lines[i].off, lines[i].len), 40) << "line " << i;
        EXPECT_EQ(lines[i].more, 0);
    }
}

TEST(AlertWrap, LongWordHardBreaks)
{
    alert_line lines[ALERT_MAX_LINES];
    const char text[] = "abcdefghij"; /* 80 pixels; the maximum is 40 (5 characters), and there is no space */

    ASSERT_EQ(alert_wrap(text, measure8, nullptr, 40, ALERT_MAX_LINES, lines), 2);
    EXPECT_EQ(line_text(text, lines[0]), "abcde");
    EXPECT_EQ(line_text(text, lines[1]), "fghij");
}

TEST(AlertWrap, WrapUsesTheMeasure)
{
    alert_line lines[ALERT_MAX_LINES];
    /* "W" is 16 pixels: "WW" is 32, so at a maximum of 24 each W goes on a line of its own. */
    const char text[] = "WW";

    ASSERT_EQ(alert_wrap(text, measure_wide_w, nullptr, 24, ALERT_MAX_LINES, lines), 2);
    EXPECT_EQ(line_text(text, lines[0]), "W");
    EXPECT_EQ(line_text(text, lines[1]), "W");
}

TEST(AlertWrap, TrailingSpacesAtBreaksAreLeftOut)
{
    alert_line lines[ALERT_MAX_LINES];
    const char text[] = "aaa   bbb"; /* the run of spaces is at the break */

    ASSERT_EQ(alert_wrap(text, measure8, nullptr, 40, ALERT_MAX_LINES, lines), 2);
    EXPECT_EQ(line_text(text, lines[0]), "aaa");
    EXPECT_EQ(line_text(text, lines[1]), "bbb");
}

TEST(AlertWrap, CutTextMarksTheLastLine)
{
    alert_line lines[ALERT_MAX_LINES];
    const char text[] = "aaa bbb ccc ddd eee fff ggg hhh iii jjj kkk lll mmm nnn ooo ppp qqq rrr sss ttt";

    int count = alert_wrap(text, measure8, nullptr, 40, 3, lines);

    ASSERT_EQ(count, 3);
    EXPECT_EQ(lines[0].more, 0);
    EXPECT_EQ(lines[1].more, 0);
    EXPECT_EQ(lines[2].more, 1);
}

TEST(AlertWrap, ManyExplicitLinesAreCutAtTheMaximum)
{
    alert_line lines[ALERT_MAX_LINES];
    const char text[] = "a\nb\nc\nd\ne\nf";

    int count = alert_wrap(text, measure8, nullptr, 80, 3, lines);

    ASSERT_EQ(count, 3);
    EXPECT_EQ(line_text(text, lines[2]), "c");
    EXPECT_EQ(lines[2].more, 1);
}

TEST(AlertLongest, WidestLineWithRoomForTheEllipsis)
{
    const char  text[] = "aaa bbb ccc";
    alert_line  lines[2] = {{0, 3, 0}, {4, 3, 1}}; /* "aaa", "bbb" cut */

    /* "aaa" is 24 pixels; "bbb" cut is 24 + "..." 24 = 48. */
    EXPECT_EQ(alert_longest(lines, 2, text, measure8, nullptr), 48);
}

TEST(AlertLongest, NoLinesIsZero)
{
    EXPECT_EQ(alert_longest(nullptr, 0, "x", measure8, nullptr), 0);
}

/* A fixed 8x8 bitmap font whose every glyph but the space is a full block, so text draws as solid
 * rectangles and measures 8 pixels a character. */
struct BlockFont
{
    std::vector<uint8_t> glyphs = std::vector<uint8_t>(256 * 8, 0xFF);
    sap_bitmap_font      bitmap;
    sap_font             font;

    BlockFont()
    {
        for(int row = 0; row < 8; row++) glyphs[0x20 * 8 + row] = 0; /* the space is empty */

        bitmap.height   = 8;
        bitmap.glyphs   = glyphs.data();
        bitmap.first    = 0;
        bitmap.last     = 255;
        bitmap.widths   = nullptr;
        bitmap.stride   = 0;
        bitmap.baseline = 7;

        font.kind   = SAP_FONT_BITMAP;
        font.height = 8;
        font.bitmap = &bitmap;
        font.ttf    = nullptr;
    }
};

TEST(AlertMeasureFont, MeasuresWithTheFont)
{
    BlockFont f;

    EXPECT_EQ(alert_measure_font(&f.font, "abc", 3), 24);
    EXPECT_EQ(alert_measure_font(&f.font, "a b", 3), 24);
}

/** A small RGBA surface for drawing tests. */
struct TestSurface
{
    static constexpr int width = 64, height = 32, pitch = width * 4;

    std::vector<uint8_t> pixels = std::vector<uint8_t>(pitch * height, 0);
    sap_surface          surface;

    TestSurface()
    {
        sap_surface_init(&surface, pixels.data(), pitch, width, height, SAP_PIXEL_RGBA);
        surface.red_shift   = 0;
        surface.green_shift = 8;
        surface.blue_shift  = 16;
        surface.scale       = 1;
    }

    sap_colour get_pixel(int x, int y) const
    {
        const uint32_t *at = reinterpret_cast<const uint32_t *>(pixels.data() + y * pitch + x * 4);
        uint32_t        px = *at;
        return sap_colour{
            static_cast<uint8_t>(px >> surface.red_shift),
            static_cast<uint8_t>(px >> surface.green_shift),
            static_cast<uint8_t>(px >> surface.blue_shift),
            static_cast<uint8_t>(px >> 24)
        };
    }

    bool any_pixel_set() const
    {
        for(uint8_t b : pixels)
            if(b != 0) return true;
        return false;
    }
};

void expect_colour(const sap_colour &c, int r, int g, int b, int a)
{
    EXPECT_EQ(c.r, r);
    EXPECT_EQ(c.g, g);
    EXPECT_EQ(c.b, b);
    EXPECT_EQ(c.a, a);
}

TEST(AlertIcon, StopDrawsARedBoxWithAWhiteGlyph)
{
    BlockFont   f;
    TestSurface s;

    /* The box is {4, 4, 20, 20}; the glyph, 8x8, centres at {10, 10}. */
    alert_draw_icon(&s.surface, &f.font, ALERT_ICON_STOP, 4, 4, 20);

    expect_colour(s.get_pixel(5, 5), 0xAA, 0x00, 0x00, 0xFF);   /* the box */
    expect_colour(s.get_pixel(23, 23), 0xAA, 0x00, 0x00, 0xFF); /* the box's far corner */
    expect_colour(s.get_pixel(12, 12), 0xFF, 0xFF, 0xFF, 0xFF); /* the glyph */
    expect_colour(s.get_pixel(10, 10), 0xFF, 0xFF, 0xFF, 0xFF); /* the glyph's corner */
    expect_colour(s.get_pixel(3, 3), 0, 0, 0, 0);               /* outside the box */
    expect_colour(s.get_pixel(24, 24), 0, 0, 0, 0);             /* outside the box */
    expect_colour(s.get_pixel(4, 24), 0, 0, 0, 0);              /* below the box */
}

TEST(AlertIcon, NoteAndReadDrawBlueBoxes)
{
    BlockFont   f;
    TestSurface s;

    alert_draw_icon(&s.surface, &f.font, ALERT_ICON_NOTE, 4, 4, 20);
    expect_colour(s.get_pixel(5, 5), 0x00, 0x00, 0xAA, 0xFF);

    TestSurface s2;
    alert_draw_icon(&s2.surface, &f.font, ALERT_ICON_READ, 4, 4, 20);
    expect_colour(s2.get_pixel(5, 5), 0x00, 0x00, 0xAA, 0xFF);
}

TEST(AlertIcon, NoIconDrawsNothing)
{
    BlockFont   f;
    TestSurface s;

    alert_draw_icon(&s.surface, &f.font, 0, 4, 4, 20);
    EXPECT_FALSE(s.any_pixel_set());

    alert_draw_icon(&s.surface, &f.font, 99, 4, 4, 20);
    EXPECT_FALSE(s.any_pixel_set());
}

} /* namespace */
