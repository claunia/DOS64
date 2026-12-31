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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file control_tests.cpp
 * @brief Unit tests for Sapphire's controls: the theme, labels and mnemonics, text fields, tree walking (hit-test,
 * offset), and the menu bar geometry.
 */

#include <cstring>

#include <gtest/gtest.h>

#include "sap_control.h"

/** Compares two colours, for GoogleTest. Static: draw_tests.cpp defines the same operator for its own file. */
static bool operator==(const sap_colour &a, const sap_colour &b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

namespace
{

/** A 16-pixel bitmap font wrapped in the sap_font abstraction (D269), for the drawing and geometry tests. */
struct TestFont
{
    uint8_t         data[256 * 16] = {};
    sap_bitmap_font bitmap{16, data};
    sap_font        font{SAP_FONT_BITMAP, 16, &bitmap, nullptr};
};

/* ----- The theme. */

TEST(SapphireTheme, ViewMaxPresetKeepsTheClassicColours)
{
    /* The classic scheme the default theme was until D454, kept as the ViewMAX preset. */
    sap_theme t;

    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_VIEWMAX, &t));

    EXPECT_EQ(t.text.r, SAP_BLACK.r);
    EXPECT_EQ(t.text.g, SAP_BLACK.g);
    EXPECT_EQ(t.text.b, SAP_BLACK.b);
    EXPECT_EQ(t.paper.r, SAP_WHITE.r);
    EXPECT_EQ(t.mnemonic.r, SAP_LIGHT_RED.r);
    EXPECT_EQ(t.title_fg.r, SAP_LIGHT_BLUE.r);
    EXPECT_EQ(t.title_bg.r, SAP_LIGHT_CYAN.r);
    EXPECT_EQ(t.desktop_fg.r, SAP_LIGHT_BLUE.r);
    EXPECT_EQ(t.desktop_bg.r, SAP_LIGHT_GRAY.r);
    EXPECT_EQ(t.face_fg.r, SAP_LIGHT_CYAN.r);
    EXPECT_EQ(t.face_bg.r, SAP_LIGHT_GRAY.r);
}

/* ----- Labels and mnemonics. */

TEST(SapphireLabel, StripsAmpersand)
{
    char  out[128];
    int   underline;

    size_t n = sap_label("&File", out, sizeof(out), &underline);
    EXPECT_EQ(n, 4u);
    EXPECT_STREQ(out, "File");
    EXPECT_EQ(underline, 0);
}

TEST(SapphireLabel, UnderlineInMiddle)
{
    char  out[128];
    int   underline;

    size_t n = sap_label("E&xit", out, sizeof(out), &underline);
    EXPECT_EQ(n, 4u);
    EXPECT_STREQ(out, "Exit");
    EXPECT_EQ(underline, 1);
}

TEST(SapphireLabel, DoubleAmpersand)
{
    char  out[128];
    int   underline;

    size_t n = sap_label("A&&B", out, sizeof(out), &underline);
    EXPECT_EQ(n, 3u);
    EXPECT_STREQ(out, "A&B");
    EXPECT_EQ(underline, -1);
}

/* A lone & at the end shows as itself, and the label ends there. */
TEST(SapphireLabel, TrailingAmpersand)
{
    char out[16];
    int  underline;

    std::memset(out, 'x', sizeof(out));
    EXPECT_EQ(sap_label("A&", out, sizeof(out), &underline), 2u);
    EXPECT_STREQ(out, "A&");
    EXPECT_EQ(underline, -1);
}

TEST(SapphireLabel, NoAmpersand)
{
    char  out[128];
    int   underline;

    size_t n = sap_label("Hello", out, sizeof(out), &underline);
    EXPECT_EQ(n, 5u);
    EXPECT_STREQ(out, "Hello");
    EXPECT_EQ(underline, -1);
}

TEST(SapphireLabel, NullUnderline)
{
    char  out[128];

    size_t n = sap_label("&File", out, sizeof(out), nullptr);
    EXPECT_EQ(n, 4u);
    EXPECT_STREQ(out, "File");
}

TEST(SapphireMnemonic, UpperCase)
{
    EXPECT_EQ(sap_mnemonic("&File"), 'F');
    EXPECT_EQ(sap_mnemonic("E&xit"), 'X');
    EXPECT_EQ(sap_mnemonic("&help"), 'H');
}

TEST(SapphireMnemonic, NoneWithoutAmpersand)
{
    EXPECT_EQ(sap_mnemonic("Hello"), 0);
}

TEST(SapphireLabelWidth, Pixels)
{
    TestFont f;
    EXPECT_EQ(sap_label_width(&f.font, "File"), 4 * 8);
    EXPECT_EQ(sap_label_width(&f.font, "&File"), 4 * 8);
    EXPECT_EQ(sap_label_width(&f.font, ""), 0);
}

/* ----- Alt+letter. */

TEST(SapphireAltLetter, MapsScanCodes)
{
    /* Scan code 0x10 is Q, 0x1E is A, 0x2C is Z (from the alt_letters table). */
    EXPECT_EQ(sap_alt_letter(0x1000, SAP_MOD_ALT), 'Q');
    EXPECT_EQ(sap_alt_letter(0x1E00, SAP_MOD_ALT), 'A');
    EXPECT_EQ(sap_alt_letter(0x2C00, SAP_MOD_ALT), 'Z');
}

/* Alt with a digit gives the digit, for a label that underlines one. */
TEST(SapphireAltLetter, MapsTheDigitRow)
{
    EXPECT_EQ(sap_alt_letter(0x7800, SAP_MOD_ALT), '1');  /* Alt+1, as the BIOS gives it */
    EXPECT_EQ(sap_alt_letter(0x8100, SAP_MOD_ALT), '0');
    EXPECT_EQ(sap_alt_letter(0x0534, SAP_MOD_ALT), '4');  /* the 4 key with Alt held */
    EXPECT_EQ(sap_alt_letter(0x0534, 0), 0);              /* the 4 key alone types */
}

TEST(SapphireAltLetter, NoAltNoLetter)
{
    /* A key with an ASCII value and no Alt held is not an Alt+letter. */
    EXPECT_EQ(sap_alt_letter(0x1041, 0), 0);
}

TEST(SapphireAltLetter, PureScanCodeWithoutAlt)
{
    /* A pure scan code (no ASCII value) maps to its letter even without Alt. */
    EXPECT_EQ(sap_alt_letter(0x1000, 0), 'Q');
}

TEST(SapphireAltLetter, AsciiKeyNoLetter)
{
    /* A key with an ASCII value and no Alt is not an Alt+letter. */
    EXPECT_EQ(sap_alt_letter(0x0041, SAP_MOD_ALT), 0);
}

/* ----- Text fields. */

TEST(SapphireField, Set)
{
    sap_field f;
    sap_field_set(&f, "Hello", 10);

    EXPECT_STREQ(f.text, "Hello");
    EXPECT_EQ(f.length, 5);
    EXPECT_EQ(f.cursor, 5);
    EXPECT_EQ(f.max, 10);
}

TEST(SapphireField, SetClampsMax)
{
    sap_field f;
    sap_field_set(&f, "Hello", 200);

    EXPECT_EQ(f.max, 79);
}

TEST(SapphireField, KeyInsertsPrintable)
{
    sap_field f;
    sap_field_set(&f, "", 10);

    EXPECT_TRUE(sap_field_key(&f, 'A', 0));
    EXPECT_STREQ(f.text, "A");
    EXPECT_EQ(f.length, 1);
    EXPECT_EQ(f.cursor, 1);

    EXPECT_TRUE(sap_field_key(&f, 'B', 0));
    EXPECT_STREQ(f.text, "AB");
    EXPECT_EQ(f.length, 2);
}

TEST(SapphireField, KeyInsertsBiosStylePrintable)
{
    sap_field f;
    sap_field_set(&f, "", 10);

    /* The keyboard gives the character in the low byte, the scan code in the high one (D402). */
    EXPECT_TRUE(sap_field_key(&f, 0x1E41, 0)); /* 'A', scan 0x1E. */
    EXPECT_TRUE(sap_field_key(&f, 0x3042, 0)); /* 'B', scan 0x30. */
    EXPECT_TRUE(sap_field_key(&f, 0x3920, 0)); /* Space, scan 0x39. */
    EXPECT_STREQ(f.text, "AB ");
    EXPECT_EQ(f.length, 3);
    EXPECT_EQ(f.cursor, 3);
}

TEST(SapphireField, KeyRejectsBiosStyleSpecialKeys)
{
    sap_field f;
    sap_field_set(&f, "AB", 10);

    EXPECT_FALSE(sap_field_key(&f, 0x3B00, 0)); /* F1. */
    EXPECT_FALSE(sap_field_key(&f, 0x011B, 0)); /* Escape. */
    EXPECT_STREQ(f.text, "AB");
    EXPECT_EQ(f.length, 2);
}

TEST(SapphireField, KeyRejectsNonPrintable)
{
    sap_field f;
    sap_field_set(&f, "", 10);

    EXPECT_FALSE(sap_field_key(&f, 0x011B, 0));  /* Escape */
    EXPECT_FALSE(sap_field_key(&f, 0x0D, 0));    /* Enter */
    EXPECT_EQ(f.length, 0);
}

TEST(SapphireField, KeyInsertsAtCursor)
{
    sap_field f;
    sap_field_set(&f, "AC", 10);

    EXPECT_TRUE(sap_field_key(&f, 0x4B00, 0)); /* Left: cursor before C. */
    EXPECT_EQ(f.cursor, 1);

    EXPECT_TRUE(sap_field_key(&f, 'B', 0));
    EXPECT_STREQ(f.text, "ABC");
    EXPECT_EQ(f.length, 3);
    EXPECT_EQ(f.cursor, 2);
}

TEST(SapphireField, KeyBackspaceDeletesBeforeCursor)
{
    sap_field f;
    sap_field_set(&f, "ABC", 10);

    EXPECT_TRUE(sap_field_key(&f, 0x0E08, 0)); /* Backspace at the end. */
    EXPECT_STREQ(f.text, "AB");
    EXPECT_EQ(f.length, 2);
    EXPECT_EQ(f.cursor, 2);

    EXPECT_TRUE(sap_field_key(&f, 0x4B00, 0)); /* Left. */
    EXPECT_TRUE(sap_field_key(&f, 0x0E08, 0)); /* Backspace before B. */
    EXPECT_STREQ(f.text, "B");
    EXPECT_EQ(f.length, 1);
    EXPECT_EQ(f.cursor, 0);

    EXPECT_TRUE(sap_field_key(&f, 0x0E08, 0)); /* Backspace at the start: nothing. */
    EXPECT_STREQ(f.text, "B");
    EXPECT_EQ(f.length, 1);
}

TEST(SapphireField, KeyCtrlBackspaceEmpties)
{
    sap_field f;
    sap_field_set(&f, "ABC", 10);

    EXPECT_TRUE(sap_field_key(&f, 0x0E08, SAP_MOD_CTRL)); /* Ctrl+Backspace, character 08h. */
    EXPECT_STREQ(f.text, "");
    EXPECT_EQ(f.length, 0);
    EXPECT_EQ(f.cursor, 0);

    sap_field_set(&f, "ABC", 10);
    EXPECT_TRUE(sap_field_key(&f, 0x0E7F, SAP_MOD_CTRL)); /* The same key, character 7Fh. */
    EXPECT_STREQ(f.text, "");
    EXPECT_EQ(f.length, 0);
    EXPECT_EQ(f.cursor, 0);

    /* Plain Backspace still deletes one character. */
    sap_field_set(&f, "ABC", 10);
    EXPECT_TRUE(sap_field_key(&f, 0x0E08, 0));
    EXPECT_STREQ(f.text, "AB");
    EXPECT_EQ(f.length, 2);
}

TEST(SapphireField, KeyDeleteDeletesAtCursor)
{
    sap_field f;
    sap_field_set(&f, "ABC", 10);

    EXPECT_TRUE(sap_field_key(&f, 0x4700, 0)); /* Home. */
    EXPECT_EQ(f.cursor, 0);

    EXPECT_TRUE(sap_field_key(&f, 0x5300, 0)); /* Delete A. */
    EXPECT_STREQ(f.text, "BC");
    EXPECT_EQ(f.length, 2);
    EXPECT_EQ(f.cursor, 0);

    EXPECT_TRUE(sap_field_key(&f, 0x4F00, 0)); /* End. */
    EXPECT_EQ(f.cursor, 2);

    EXPECT_TRUE(sap_field_key(&f, 0x5300, 0)); /* Delete at the end: nothing. */
    EXPECT_STREQ(f.text, "BC");
    EXPECT_EQ(f.length, 2);
}

TEST(SapphireField, KeyArrowsMoveCursorWithinText)
{
    sap_field f;
    sap_field_set(&f, "AB", 10);

    EXPECT_TRUE(sap_field_key(&f, 0x4B00, 0)); /* Left. */
    EXPECT_TRUE(sap_field_key(&f, 0x4B00, 0)); /* Left. */
    EXPECT_TRUE(sap_field_key(&f, 0x4B00, 0)); /* Left at the start: stays. */
    EXPECT_EQ(f.cursor, 0);

    EXPECT_TRUE(sap_field_key(&f, 0x4D00, 0)); /* Right. */
    EXPECT_TRUE(sap_field_key(&f, 0x4D00, 0)); /* Right. */
    EXPECT_TRUE(sap_field_key(&f, 0x4D00, 0)); /* Right at the end: stays. */
    EXPECT_EQ(f.cursor, 2);
    EXPECT_STREQ(f.text, "AB");
}

TEST(SapphireField, KeyRejectsWhenFull)
{
    sap_field f;
    sap_field_set(&f, "1234567890", 10);

    EXPECT_FALSE(sap_field_key(&f, 'A', 0));
    EXPECT_EQ(f.length, 10);
}

/* ----- Tree walking: hit-test. */

/** Builds a simple tree: a root box with two selectable button children. */
struct TestTree
{
    sap_object root;
    sap_object btn1;
    sap_object btn2;

    TestTree()
    {
        memset(&root, 0, sizeof(root));
        root.kind = SAP_OBJ_BOX;
        root.x = 0; root.y = 0; root.w = 200; root.h = 100;

        memset(&btn1, 0, sizeof(btn1));
        btn1.kind = SAP_OBJ_BUTTON;
        btn1.flags = SAP_OBJ_FLAG_SELECTABLE;
        btn1.x = 10; btn1.y = 10; btn1.w = 80; btn1.h = 20;

        memset(&btn2, 0, sizeof(btn2));
        btn2.kind = SAP_OBJ_BUTTON;
        btn2.flags = SAP_OBJ_FLAG_SELECTABLE;
        btn2.x = 10; btn2.y = 40; btn2.w = 80; btn2.h = 20;

        root.child = &btn1;
        root.last = &btn2;
        btn1.next = &btn2;
    }
};

TEST(SapphireTreeFind, HitsSelectableChild)
{
    TestTree t;

    sap_object *found = sap_tree_find(&t.root, 0, 0, 20, 15);
    EXPECT_EQ(found, &t.btn1);
}

TEST(SapphireTreeFind, HitsSecondChild)
{
    TestTree t;

    sap_object *found = sap_tree_find(&t.root, 0, 0, 20, 45);
    EXPECT_EQ(found, &t.btn2);
}

TEST(SapphireTreeFind, MissesNonSelectable)
{
    TestTree t;

    /* The root is not selectable. */
    sap_object *found = sap_tree_find(&t.root, 0, 0, 150, 80);
    EXPECT_EQ(found, nullptr);
}

TEST(SapphireTreeFind, MissesOutsideBounds)
{
    TestTree t;

    sap_object *found = sap_tree_find(&t.root, 0, 0, 500, 500);
    EXPECT_EQ(found, nullptr);
}

TEST(SapphireTreeFind, HiddenChildNotFound)
{
    TestTree t;
    t.btn1.flags |= SAP_OBJ_FLAG_HIDDEN;

    sap_object *found = sap_tree_find(&t.root, 0, 0, 20, 15);
    EXPECT_EQ(found, nullptr);
}

TEST(SapphireTreeFind, NullTree)
{
    EXPECT_EQ(sap_tree_find(nullptr, 0, 0, 0, 0), nullptr);
}

/* ----- Tree walking: absolute position. */

TEST(SapphireTreeOffset, RootPosition)
{
    TestTree t;

    int x, y;
    sap_tree_offset(&t.root, &t.root, 100, 200, &x, &y);
    EXPECT_EQ(x, 100);
    EXPECT_EQ(y, 200);
}

TEST(SapphireTreeOffset, ChildPosition)
{
    TestTree t;

    int x, y;
    sap_tree_offset(&t.root, &t.btn1, 100, 200, &x, &y);
    EXPECT_EQ(x, 110);  /* 100 + 10 */
    EXPECT_EQ(y, 210);  /* 200 + 10 */
}

TEST(SapphireTreeOffset, SecondChildPosition)
{
    TestTree t;

    int x, y;
    sap_tree_offset(&t.root, &t.btn2, 100, 200, &x, &y);
    EXPECT_EQ(x, 110);
    EXPECT_EQ(y, 240);  /* 200 + 40 */
}

/* ----- Menu bar geometry. */

/** Builds a menu bar: a root box with two titles, each with a pull-down. */
struct TestMenuBar
{
    sap_object root;
    sap_object title1, title2;
    sap_object pull1, pull2;
    sap_object item1, item2;
    TestFont   tf;

    TestMenuBar()
    {
        memset(&root, 0, sizeof(root));
        root.kind = SAP_OBJ_BOX;
        root.w = 640; root.h = 18;

        memset(&title1, 0, sizeof(title1));
        title1.kind = SAP_OBJ_BOX;
        title1.flags = SAP_OBJ_FLAG_SELECTABLE;
        title1.text = "&File";
        title1.w = 64; title1.h = 17;

        memset(&title2, 0, sizeof(title2));
        title2.kind = SAP_OBJ_BOX;
        title2.flags = SAP_OBJ_FLAG_SELECTABLE;
        title2.text = "&Options";
        title2.w = 64; title2.h = 17;

        memset(&pull1, 0, sizeof(pull1));
        pull1.kind = SAP_OBJ_BOX;

        memset(&pull2, 0, sizeof(pull2));
        pull2.kind = SAP_OBJ_BOX;

        memset(&item1, 0, sizeof(item1));
        item1.kind = SAP_OBJ_TEXT;
        item1.flags = SAP_OBJ_FLAG_SELECTABLE;
        item1.text = "E&xit";
        item1.h = 16;

        memset(&item2, 0, sizeof(item2));
        item2.kind = SAP_OBJ_TEXT;
        item2.flags = SAP_OBJ_FLAG_SELECTABLE;
        item2.text = "&About";
        item2.h = 16;

        title1.child = &pull1; title1.last = &pull1;
        title2.child = &pull2; title2.last = &pull2;
        pull1.child = &item1; pull1.last = &item1;
        pull2.child = &item2; pull2.last = &item2;

        root.child = &title1; root.last = &title2;
        title1.next = &title2;
    }
};

TEST(SapphireMenuBar, Count)
{
    TestMenuBar m;
    EXPECT_EQ(sap_menu_bar_count(&m.root), 2);
}

TEST(SapphireMenuBar, CountEmpty)
{
    sap_object empty = {0};
    EXPECT_EQ(sap_menu_bar_count(&empty), 0);
    EXPECT_EQ(sap_menu_bar_count(nullptr), 0);
}

TEST(SapphireMenuBar, TitleByIndex)
{
    TestMenuBar m;
    EXPECT_EQ(sap_menu_bar_title(&m.root, 0), &m.title1);
    EXPECT_EQ(sap_menu_bar_title(&m.root, 1), &m.title2);
    EXPECT_EQ(sap_menu_bar_title(&m.root, 2), nullptr);
}

TEST(SapphireMenuBar, PulldownByIndex)
{
    TestMenuBar m;
    EXPECT_EQ(sap_menu_bar_pulldown(&m.root, 0), &m.pull1);
    EXPECT_EQ(sap_menu_bar_pulldown(&m.root, 1), &m.pull2);
}

TEST(SapphireMenuBar, TitleRect)
{
    TestMenuBar m;

    sap_rect r0 = sap_menu_title_rect(&m.tf.font, &m.root, 0, 640);
    EXPECT_GT(r0.w, 0);
    EXPECT_GT(r0.h, 0);

    sap_rect r1 = sap_menu_title_rect(&m.tf.font, &m.root, 1, 640);
    EXPECT_GT(r1.x, r0.x);  /* Second title is to the right of the first. */
}

TEST(SapphireMenuBar, AtHitTest)
{
    TestMenuBar m;

    sap_rect r0 = sap_menu_title_rect(&m.tf.font, &m.root, 0, 640);
    int hit = sap_menu_bar_at(&m.tf.font, &m.root, r0.x + 1, r0.y + 1, 640);
    EXPECT_EQ(hit, 0);
}

TEST(SapphireMenuBar, AtMiss)
{
    TestMenuBar m;
    EXPECT_EQ(sap_menu_bar_at(&m.tf.font, &m.root, 1000, 1000, 640), -1);
}

/* ----- Tree and menu drawing (D402). */

#include <vector>

/** The colour a pattern fill puts at (x, y): the pattern is anchored to the surface, as sap_draw_pattern_fill()
 *  draws it, so whether a pixel takes the foreground or the background depends on its position. */
static sap_colour PatternAt(const sap_pattern &pattern, int x, int y, sap_colour foreground, sap_colour background)
{ return pattern.rows[y & 7] & (0x80 >> (x & 7)) ? foreground : background; }

/** A small RGBA surface for drawing tests. */
struct DrawSurface
{
    static constexpr int pitch = 64 * 4, width = 64, height = 48;

    std::vector<uint8_t> pixels = std::vector<uint8_t>(pitch * height, 0x55);
    sap_surface          s;
    TestFont             tf;
    sap_theme            theme;

    DrawSurface()
    {
        sap_surface_init(&s, pixels.data(), pitch, width, height, SAP_PIXEL_RGBA);

        /* A minimal 8x16 font: all glyphs blank except a filled block for 'A'. */
        for(int row = 0; row < 16; row++) tf.data['A' * 16 + row] = 0xFF;

        theme = sap_theme_default();
    }

    sap_colour At(int x, int y) const
    {
        const uint8_t *p = &pixels[(size_t)y * pitch + (size_t)x * 4];
        return {p[0], p[1], p[2], p[3]};
    }

    int CountNotUnset() const
    {
        sap_colour unset = {0x55, 0x55, 0x55, 0x55};
        int n = 0;
        for(int y = 0; y < height; y++)
            for(int x = 0; x < width; x++)
            {
                sap_colour c = At(x, y);
                if(!(c.r == unset.r && c.g == unset.g && c.b == unset.b && c.a == unset.a)) n++;
            }
        return n;
    }
};

TEST(SapphireTreeDraw, DrawsBox)
{
    DrawSurface t;

    sap_object root = {0};
    root.kind = SAP_OBJ_BOX;
    root.x = 0; root.y = 0; root.w = 40; root.h = 30;

    sap_tree_draw(&t.s, &t.tf.font, &t.theme, &root, 0, 0);

    /* The box draws its fill and frame, so some pixels change. */
    EXPECT_GT(t.CountNotUnset(), 0);
}

TEST(SapphireTreeDraw, DrawsButton)
{
    DrawSurface t;

    sap_object root = {0};
    root.kind = SAP_OBJ_BOX;
    root.x = 0; root.y = 0; root.w = 60; root.h = 40;

    sap_object btn = {0};
    btn.kind = SAP_OBJ_BUTTON;
    btn.flags = SAP_OBJ_FLAG_SELECTABLE;
    btn.text = "OK";
    btn.x = 10; btn.y = 10; btn.w = 40; btn.h = 20;

    root.child = &btn;
    root.last = &btn;

    sap_tree_draw(&t.s, &t.tf.font, &t.theme, &root, 0, 0);

    EXPECT_GT(t.CountNotUnset(), 0);
}

TEST(SapphireTreeDraw, DrawsText)
{
    DrawSurface t;

    sap_object root = {0};
    root.kind = SAP_OBJ_BOX;
    root.x = 0; root.y = 0; root.w = 60; root.h = 40;

    sap_object text = {0};
    text.kind = SAP_OBJ_TEXT;
    text.text = "AAA";
    text.x = 5; text.y = 5; text.w = 50; text.h = 16;

    root.child = &text;
    root.last = &text;

    sap_tree_draw(&t.s, &t.tf.font, &t.theme, &root, 0, 0);

    /* The text glyphs are drawn (our test font has 'A' as a filled block). */
    EXPECT_GT(t.CountNotUnset(), 0);
}

/* A label with no width, as a resource's "TEXT x,y,0,16", still draws: one line, as long as its text. */
TEST(SapphireTreeDraw, DrawsTextWithoutAWidth)
{
    DrawSurface t;

    sap_object text = {0};
    text.kind = SAP_OBJ_TEXT;
    text.text = "AAA AAA";
    text.x = 5; text.y = 5; text.w = 0; text.h = 16;

    int before = t.CountNotUnset();
    sap_tree_draw(&t.s, &t.tf.font, &t.theme, &text, 0, 0);

    EXPECT_GT(t.CountNotUnset(), before);
}

/* A push button is a raised box (D438): a rounded outline, light inside its top and left, dark inside its
 * bottom and right, two pixels of each when it is the default, and the edges change places when it is held. */
TEST(SapphireTreeDraw, ButtonIsARaisedBox)
{
    DrawSurface t;

    sap_object btn = {0};
    btn.kind = SAP_OBJ_BUTTON;
    btn.x = 4; btn.y = 4; btn.w = 40; btn.h = 22;

    sap_colour unset = t.At(4, 4);

    sap_tree_draw(&t.s, &t.tf.font, &t.theme, &btn, 0, 0);

    EXPECT_EQ(t.At(4, 4), unset);              /* The corner pixel stays out of the outline. */
    EXPECT_EQ(t.At(5, 4), t.theme.text);
    EXPECT_EQ(t.At(4, 5), t.theme.text);
    EXPECT_EQ(t.At(6, 5), t.theme.highlight);  /* The bezel's top. */
    EXPECT_EQ(t.At(5, 10), t.theme.highlight); /* Its left. */
    EXPECT_EQ(t.At(42, 10), t.theme.shadow);   /* Its right. */
    EXPECT_EQ(t.At(20, 24), t.theme.shadow);   /* Its bottom. */
    EXPECT_FALSE(t.At(6, 10) == t.theme.highlight); /* One pixel only. */

    btn.flags = SAP_OBJ_FLAG_DEFAULT;
    sap_tree_draw(&t.s, &t.tf.font, &t.theme, &btn, 0, 0);

    EXPECT_EQ(t.At(6, 10), t.theme.highlight);
    EXPECT_EQ(t.At(41, 10), t.theme.shadow);

    btn.flags = 0;
    btn.state = SAP_OBJ_STATE_SELECTED;
    sap_tree_draw(&t.s, &t.tf.font, &t.theme, &btn, 0, 0);

    EXPECT_EQ(t.At(5, 10), t.theme.shadow);
    EXPECT_EQ(t.At(42, 10), t.theme.highlight);
}

/* A check box and a field are wells (D438): dark inside the top and left of the outline, over the paper. */
TEST(SapphireTreeDraw, CheckBoxAndFieldAreWells)
{
    DrawSurface t;

    sap_object check = {0};
    check.kind = SAP_OBJ_CHECK;
    check.x = 4; check.y = 4; check.w = 40; check.h = 16;
    check.state = SAP_OBJ_STATE_CHECKED;

    sap_tree_draw(&t.s, &t.tf.font, &t.theme, &check, 0, 0);

    /* The box is 12 pixels, the test font's 16 less 4, centered in the object's 16 rows: rows 6 to 17. */
    EXPECT_EQ(t.At(4, 6), t.theme.text);
    EXPECT_EQ(t.At(5, 7), t.theme.shadow);
    EXPECT_EQ(t.At(14, 10), t.theme.highlight);
    EXPECT_EQ(t.At(7, 9), t.theme.text);   /* The cross's first pixel. */
    EXPECT_EQ(t.At(12, 9), t.theme.text);  /* And the other stroke's. */
    EXPECT_EQ(t.At(6, 12), t.theme.paper);

    sap_field field;
    sap_field_set(&field, "", 8);

    sap_object obj = {0};
    obj.kind  = SAP_OBJ_FIELD;
    obj.x = 4; obj.y = 24; obj.w = 40; obj.h = 20;
    obj.value = (uintptr_t)&field;

    sap_tree_draw(&t.s, &t.tf.font, &t.theme, &obj, 0, 0);

    EXPECT_EQ(t.At(4, 24), t.theme.text);
    EXPECT_EQ(t.At(5, 25), t.theme.shadow);
    EXPECT_EQ(t.At(42, 30), t.theme.highlight);
    EXPECT_EQ(t.At(20, 30), t.theme.paper);
}

/* A tab (D438) is open at the bottom when it is the open one, and filled with the paper; the others start
 * two pixels lower, have the face and close with a line. */
TEST(SapphireTreeDraw, TabsOpenAndClosed)
{
    DrawSurface t;

    sap_object tab = {0};
    tab.kind  = SAP_OBJ_BUTTON;
    tab.flags = SAP_OBJ_FLAG_TAB;
    tab.state = SAP_OBJ_STATE_CHECKED | SAP_OBJ_STATE_DISABLED;
    tab.x = 4; tab.y = 4; tab.w = 30; tab.h = 20;

    sap_tree_draw(&t.s, &t.tf.font, &t.theme, &tab, 0, 0);

    EXPECT_EQ(t.At(10, 4), t.theme.text);       /* The top line. */
    EXPECT_EQ(t.At(10, 5), t.theme.highlight);
    EXPECT_EQ(t.At(10, 23), t.theme.paper);     /* No line closes it. */
    EXPECT_EQ(t.At(32, 12), t.theme.shadow);

    tab.state = 0;
    tab.x     = 40;
    tab.w     = 20;
    sap_tree_draw(&t.s, &t.tf.font, &t.theme, &tab, 0, 0);

    EXPECT_FALSE(t.At(46, 4) == t.theme.text);   /* Two pixels lower. */
    EXPECT_EQ(t.At(46, 6), t.theme.text);
    EXPECT_EQ(t.At(46, 23), t.theme.text);      /* Closed with a line. */
}

TEST(SapphireTreeDraw, HiddenObjectNotDrawn)
{
    DrawSurface t;

    sap_object root = {0};
    root.kind = SAP_OBJ_BOX;
    root.x = 0; root.y = 0; root.w = 60; root.h = 40;

    sap_object btn = {0};
    btn.kind = SAP_OBJ_BUTTON;
    btn.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_HIDDEN;
    btn.text = "OK";
    btn.x = 10; btn.y = 10; btn.w = 40; btn.h = 20;

    root.child = &btn;
    root.last = &btn;

    int before = t.CountNotUnset();
    sap_tree_draw(&t.s, &t.tf.font, &t.theme, &root, 0, 0);
    int after = t.CountNotUnset();

    /* Only the root box is drawn; the hidden button is not. */
    EXPECT_GT(after, before);
}

TEST(SapphireTreeDraw, FocusedCheckRingsItsLabelWithDots)
{
    DrawSurface focused, plain;

    sap_object root = {0};
    root.kind = SAP_OBJ_BOX;
    root.x = 0; root.y = 0; root.w = 60; root.h = 40;

    sap_object check = {0};
    check.kind = SAP_OBJ_CHECK;
    check.flags = SAP_OBJ_FLAG_SELECTABLE;
    check.text = "AAA";
    check.x = 2; check.y = 2; check.w = 50; check.h = 16;

    sap_object focused_check = check;
    focused_check.state = SAP_OBJ_STATE_FOCUSED;

    sap_object plain_root = root, focused_root = root;
    plain_root.child = plain_root.last = &check;
    focused_root.child = focused_root.last = &focused_check;

    sap_tree_draw(&plain.s, &plain.tf.font, &plain.theme, &plain_root, 0, 0);
    sap_tree_draw(&focused.s, &focused.tf.font, &focused.theme, &focused_root, 0, 0);

    /* With the 8x16 test font the label starts at x = 2 + 12 + 6 = 20, y = 2, and the focus ring's top
     * edge is y = 1 from x = 18, every other pixel: (18, 1) is touched by nothing else. */
    sap_colour dot = focused.At(18, 1), text = focused.theme.text;
    EXPECT_EQ(dot.r, text.r);
    EXPECT_EQ(dot.g, text.g);
    EXPECT_EQ(dot.b, text.b);
    EXPECT_EQ(dot.a, text.a);

    sap_colour bare = plain.At(18, 1), paper = plain.theme.paper;
    EXPECT_EQ(bare.r, paper.r);
    EXPECT_EQ(bare.g, paper.g);
    EXPECT_EQ(bare.b, paper.b);
    EXPECT_EQ(bare.a, paper.a);
}

TEST(SapphireMenuBarDraw, DrawsTitles)
{
    DrawSurface t;
    TestMenuBar m;

    sap_menu_bar_draw(&t.s, &t.tf.font, &t.theme, &m.root, 64, -1);

    EXPECT_GT(t.CountNotUnset(), 0);
}

TEST(SapphireMenuBarDraw, DrawsOpenMenu)
{
    DrawSurface t;
    TestMenuBar m;

    /* Menu 0 is open. */
    sap_menu_bar_draw(&t.s, &t.tf.font, &t.theme, &m.root, 64, 0);

    EXPECT_GT(t.CountNotUnset(), 0);
}

TEST(SapphireMenuPulldownDraw, DrawsItems)
{
    DrawSurface t;
    TestMenuBar m;

    sap_menu_pulldown_draw(&t.s, &t.tf.font, &t.theme, &m.root, 0, 64, -1);

    EXPECT_GT(t.CountNotUnset(), 0);
}

TEST(SapphireMenuPulldownDraw, DrawsSelectedItem)
{
    DrawSurface t;
    TestMenuBar m;

    /* Item 0 is selected. */
    sap_menu_pulldown_draw(&t.s, &t.tf.font, &t.theme, &m.root, 0, 64, 0);

    EXPECT_GT(t.CountNotUnset(), 0);
}

TEST(SapphireMenuPulldownDraw, DrawsTheTickOfACheckedItem)
{
    /* A checked item shows a tick in the margin left of its text (D468): seven columns by six rows from two
     *  pixels inside the pull-down, centred in the item's height. The test font draws no glyph but 'A', so
     *  the margin holds nothing else. */
    DrawSurface plain, checked;
    TestMenuBar a, b;

    b.item1.state = SAP_OBJ_STATE_CHECKED;

    sap_menu_pulldown_draw(&plain.s, &plain.tf.font, &plain.theme, &a.root, 0, 64, -1);
    sap_menu_pulldown_draw(&checked.s, &checked.tf.font, &checked.theme, &b.root, 0, 64, -1);

    sap_rect r  = sap_menu_pulldown_rect(&checked.tf.font, &b.root, 0, 64);
    int      x  = r.x + 2;
    int      cy = r.y + 2 + (16 - 6) / 2;    /* The first item is 16 high, two rows under the frame. */

    /* The tick's shape: '#' is ink. */
    static const char *const shape[6] = {
        "......#",
        ".....##",
        "#...##.",
        "##.##..",
        ".###...",
        "..#....",
    };

    for(int row = 0; row < 6; row++)
        for(int col = 0; col < 7; col++)
        {
            EXPECT_EQ(checked.At(x + col, cy + row), shape[row][col] == '#' ? checked.theme.text : checked.theme.paper)
                << "column " << col << ", row " << row;
            EXPECT_EQ(plain.At(x + col, cy + row), plain.theme.paper) << "column " << col << ", row " << row;
        }
}

TEST(SapphireMenuPulldownDraw, DimsTheTickOfADisabledItem)
{
    DrawSurface t;
    TestMenuBar m;

    m.item1.state = SAP_OBJ_STATE_CHECKED | SAP_OBJ_STATE_DISABLED;

    sap_menu_pulldown_draw(&t.s, &t.tf.font, &t.theme, &m.root, 0, 64, -1);

    sap_rect r = sap_menu_pulldown_rect(&t.tf.font, &m.root, 0, 64);

    /* The tick's lowest point: column 2, row 5. */
    EXPECT_EQ(t.At(r.x + 2 + 2, r.y + 2 + (16 - 6) / 2 + 5), t.theme.shadow);
}

TEST(SapphireMenuBarDraw, UnderlineSitsBelowTheTextCell)
{
    /* The mnemonic underline goes a row under the baseline (D427): for the 16-pixel test font, the row
     *  below its cell, inside the bar and clear of the border. "&File" underlines its first letter, and
     *  the test font draws no glyph but 'A', so only the underline marks the row. */
    DrawSurface t;
    TestMenuBar m;

    sap_menu_bar_draw(&t.s, &t.tf.font, &t.theme, &m.root, 64, -1);

    sap_rect r  = sap_menu_title_rect(&t.tf.font, &m.root, 0, 64);
    int      mh = r.h + 1;               /* The title rect stops one row above the bar's height. */
    int      ty = (mh - 16) / 2;         /* The text centers in the bar. */
    int      ux = r.x + 4;               /* The title text starts 4 pixels into its rect. */

    EXPECT_EQ(sap_font_underline_row(&t.tf.font), 16);
    EXPECT_EQ(t.At(ux, ty + 16), t.theme.mnemonic);     /* The underline row, below the cell. */
    EXPECT_EQ(t.At(ux + 7, ty + 16), t.theme.mnemonic); /* Its last pixel: the letter is 8 wide. */
    EXPECT_EQ(t.At(ux, ty + 15), t.theme.paper);        /* The cell's last row stays clear. */
    EXPECT_EQ(t.At(ux, ty + 17), t.theme.paper);        /* Clear of the bar's border below. */
}

TEST(SapphireMenuPulldownRect, DefaultItemHeightKeepsRoomForTheUnderline)
{
    /* An item without its own height takes the line height plus two rows, so the underline under the
     *  baseline fits inside the item with a clear row below the letters (D427). */
    DrawSurface t;
    TestMenuBar m;

    m.item1.h = 0;

    sap_rect r = sap_menu_pulldown_rect(&t.tf.font, &m.root, 0, 64);

    EXPECT_EQ(r.h, 4 + 16 + 2); /* The box's padding plus one default-height item. */
}

TEST(SapphireMenuPulldownAt, FindsTheItemsWhereTheyAreDrawn)
{
    DrawSurface t;
    TestMenuBar m;
    sap_object  items[4] = {};

    /* An item, a separator, a disabled item and another item, all of the default height. */
    for(int i = 0; i < 4; i++)
    {
        items[i].kind = SAP_OBJ_TEXT;
        items[i].text = i == 1 ? nullptr : "Item";
        items[i].next = i < 3 ? &items[i + 1] : nullptr;
    }

    items[1].flags = SAP_OBJ_FLAG_SEPARATOR;
    items[2].state = SAP_OBJ_STATE_DISABLED;
    m.pull1.child  = &items[0];
    m.pull1.last   = &items[3];

    const sap_font *f = &t.tf.font;
    sap_rect        r = sap_menu_pulldown_rect(f, &m.root, 0, 640);
    const int       h = f->height + 2, x = r.x + r.w / 2;

    ASSERT_EQ(r.h, 4 + 4 * h);

    const int expected[4] = {0, -1, -1, 3};

    for(int i = 0; i < 4; i++)
        for(int y = r.y + 2 + i * h; y < r.y + 2 + (i + 1) * h; y++)
            EXPECT_EQ(sap_menu_pulldown_at(f, &m.root, 0, 640, x, y), expected[i]) << "row " << y;

    /* Outside the items: the border and its padding, and beside the menu. */
    EXPECT_EQ(sap_menu_pulldown_at(f, &m.root, 0, 640, x, r.y + 1), -1);
    EXPECT_EQ(sap_menu_pulldown_at(f, &m.root, 0, 640, x, r.y + r.h - 2), -1);
    EXPECT_EQ(sap_menu_pulldown_at(f, &m.root, 0, 640, r.x, r.y + 4), -1);
    EXPECT_EQ(sap_menu_pulldown_at(f, &m.root, 0, 640, r.x + r.w - 1, r.y + 4), -1);
}

/* ----- Window frame drawing (D402). */

TEST(SapphireWindowDraw, DrawsFrameTitleBarAndBoxes)
{
    DrawSurface d;
    sap_colour  unset = {0x55, 0x55, 0x55, 0x55};

    sap_window *w = sap_window_create({4, 4, 60, 40}, "AAAA");
    ASSERT_NE(w, nullptr);
    sap_window_set_close(w, true);
    sap_window_set_size(w, true);
    sap_window_show(w, true);

    sap_window_draw(&d.s, w, &d.tf.font, &d.theme, true);

    /* The frame: a black outline all around, with the dark bezel inside it on the bottom and right edges
     *  only — the top and left are just the outline, and the title bar meets it directly (D435). Window at
     *  (4,4) 60x40: the outline ring at x/y 4 and 63/43, the dark bezel rows 41..42 and columns 61..62. */
    EXPECT_EQ(d.At(4, 4), d.theme.text);
    EXPECT_EQ(d.At(63, 43), d.theme.text);
    EXPECT_EQ(d.At(4, 20), d.theme.text);    /* The left outline, midway. */
    EXPECT_EQ(d.At(63, 20), d.theme.text);   /* The right outline, midway. */
    EXPECT_EQ(d.At(30, 41), d.theme.shadow); /* The dark bezel, bottom edge. */
    EXPECT_EQ(d.At(30, 42), d.theme.shadow);
    EXPECT_EQ(d.At(61, 20), d.theme.shadow); /* The dark bezel, right edge. */
    EXPECT_EQ(d.At(62, 42), d.theme.shadow);

    /* The title bar starts directly inside the top outline — no light bezel strip (D435); the bar is rows
     *  5..21, the close box x 5..21, the size box x 44..60. */
    EXPECT_EQ(d.At(22, 5), d.theme.title_fg); /* The pattern meets the outline at the top. */

    /* The title bar filled with the active title pattern in its two colours, clear of the boxes; x 22..23
     *  lie between the close box and the title's paper box. */
    auto title = [&](int x, int y)
    { return PatternAt(d.theme.title_pattern, x, y, d.theme.title_fg, d.theme.title_bg); };
    EXPECT_EQ(d.At(22, 10), title(22, 10));
    EXPECT_EQ(d.At(23, 10), title(23, 10));
    EXPECT_FALSE(title(22, 10) == title(23, 10)); /* Both colours of the pattern show. */

    /* The title sits on a paper box as high as the bar (D428, D439): the text's 16 rows are 5..20, and the
     *  box's paper shows on row 21 under them. */
    EXPECT_EQ(d.At(30, 21), d.theme.paper);

    /* The close box's X and the size box's diagonal, in the text colour. */
    EXPECT_EQ(d.At(13, 13), d.theme.text); /* The X's centre. */
    EXPECT_EQ(d.At(16, 16), d.theme.text); /* One arm of the X. */
    EXPECT_EQ(d.At(57, 18), d.theme.text); /* The size diagonal's first pixel. */

    /* The title text: 'A' is a filled 8x16 block in the test font, drawn in the theme's text colour, black
     *  on the paper box whatever the theme (D428), and clipped with its box to the 18 pixels between the
     *  boxes, x 24..41. */
    EXPECT_EQ(d.At(24, 5), d.theme.text);
    EXPECT_EQ(d.At(41, 5), d.theme.text); /* The last 'A', still inside the clip. */
    EXPECT_EQ(d.At(42, 5), title(42, 5)); /* Clipped away: the bar's pattern, before the size box. */
    EXPECT_EQ(d.At(43, 5), d.theme.text); /* The size box's outline, on the pixel left of it (D438). */

    /* The content area is left for the program. */
    EXPECT_EQ(d.At(30, 30), unset);
    EXPECT_EQ(d.At(5, 25), unset);

    sap_window_destroy(w);
}

/* The square where the two scroll bars meet is painted, not left to show what was under the window. */
TEST(SapphireWindowDraw, PaintsTheCornerBetweenTheScrollBars)
{
    DrawSurface d;
    sap_colour  unset = {0x55, 0x55, 0x55, 0x55};

    sap_window *w = sap_window_create({0, 0, 64, 48}, "A");
    ASSERT_NE(w, nullptr);
    sap_window_set_vscroll(w, {20, 10, 0});
    sap_window_set_hscroll(w, {20, 10, 0});
    sap_window_show(w, true);

    sap_window_draw(&d.s, w, &d.tf.font, &d.theme, true);

    sap_rect c = sap_window_content(w);
    EXPECT_FALSE(d.At(c.x + c.w + SAP_WIN_BOX / 2, c.y + c.h + SAP_WIN_BOX / 2) == unset);

    sap_window_destroy(w);
}

TEST(SapphireWindowDraw, InactiveTitleAndInfoLine)
{
    DrawSurface d;

    sap_window *w = sap_window_create({4, 4, 60, 40}, "A");
    ASSERT_NE(w, nullptr);
    sap_window_set_info(w, "A");
    sap_window_show(w, true);

    sap_window_draw(&d.s, w, &d.tf.font, &d.theme, false);

    /* An inactive window's title bar takes the inactive background; the bar is rows 5..21 and starts
     *  directly inside the top outline (D435). */
    EXPECT_EQ(d.At(15, 10), d.theme.inactive_bg);

    /* The information line under the title bar: rows 25..40, clipped to the frame's interior so it cannot
     *  paint over the bottom bezel (D435), filled with the info pattern, its text 2 pixels into the strip in
     *  the theme's text colour. */
    auto info = [&](int x, int y) { return PatternAt(d.theme.info_pattern, x, y, d.theme.info_fg, d.theme.info_bg); };
    EXPECT_EQ(d.At(21, 30), info(21, 30));
    EXPECT_EQ(d.At(7, 25), d.theme.text);  /* The 'A' block's first pixel. */
    EXPECT_EQ(d.At(15, 25), info(15, 25)); /* Right of the glyph. */

    sap_window_destroy(w);
}

TEST(SapphireWindowDraw, PaintsGapRowsAndSeparatorAboveContent)
{
    /* The rows the layout leaves between the title bar, the information strip and the content area must be
     *  painted, or stale pixels show through them as dotted lines cut in the middle; the row above the
     *  content carries ViewMAX 2's dotted separator, the full width of the content (D425). Window at (4,4)
     *  60x46, tall enough that the content area exists inside the asymmetric frame (D435): title bar rows
     *  5..21, gap rows 22..24, info strip rows 25..41, separator row 42, content from row 43. */
    DrawSurface d;

    sap_window *w = sap_window_create({4, 4, 60, 46}, "A");
    ASSERT_NE(w, nullptr);
    sap_window_set_info(w, "A");
    sap_window_show(w, true);

    sap_window_draw(&d.s, w, &d.tf.font, &d.theme, true);

    /* The rows between the title bar and the info strip: painted paper, and on the last of them the dotted
     *  line that parts the title bar from the rest of the window, from one side of the frame to the other
     *  (D440): x 5..60, dots at odd x. */
    EXPECT_EQ(d.At(30, 22), d.theme.paper);
    EXPECT_EQ(d.At(30, 23), d.theme.paper);
    EXPECT_EQ(d.At(5, 24), d.theme.text);
    EXPECT_EQ(d.At(6, 24), d.theme.paper);
    EXPECT_EQ(d.At(59, 24), d.theme.text);
    EXPECT_EQ(d.At(5, 23), d.theme.paper);

    /* The separator row above the content: a dot at the content's left edge, paper between the dots, dots
     *  to the content's right edge (56 wide from x 5, dots at odd x, so the last dot at x 59). */
    EXPECT_EQ(d.At(5, 42), d.theme.text);
    EXPECT_EQ(d.At(6, 42), d.theme.paper);
    EXPECT_EQ(d.At(7, 42), d.theme.text);
    EXPECT_EQ(d.At(59, 42), d.theme.text);
    EXPECT_EQ(d.At(60, 42), d.theme.paper);

    /* The content area below is left for the program. */
    sap_colour unset = {0x55, 0x55, 0x55, 0x55};
    EXPECT_EQ(d.At(30, 43), unset);
    EXPECT_EQ(d.At(30, 46), unset);

    sap_window_destroy(w);
}

TEST(SapphireWindowDraw, SeparatorDirectlyUnderTitleBarWhenNoInfoLine)
{
    /* With no information line the content starts after the title bar's gap rows, and the last gap row
     *  carries the separator (D425). Window at (4,4) 60x40: title bar rows 5..21, gap rows 22..24,
     *  separator row 24, content from row 25. */
    DrawSurface d;

    sap_window *w = sap_window_create({4, 4, 60, 40}, "A");
    ASSERT_NE(w, nullptr);
    sap_window_show(w, true);

    sap_window_draw(&d.s, w, &d.tf.font, &d.theme, true);

    /* The gap rows under the title bar: painted paper. */
    EXPECT_EQ(d.At(30, 22), d.theme.paper);
    EXPECT_EQ(d.At(30, 23), d.theme.paper);

    EXPECT_EQ(d.At(5, 24), d.theme.text);
    EXPECT_EQ(d.At(6, 24), d.theme.paper);
    EXPECT_EQ(d.At(7, 24), d.theme.text);
    EXPECT_EQ(d.At(59, 24), d.theme.text);
    EXPECT_EQ(d.At(60, 24), d.theme.paper);

    /* The content area below is still left for the program. */
    sap_colour unset = {0x55, 0x55, 0x55, 0x55};
    EXPECT_EQ(d.At(5, 25), unset);
    EXPECT_EQ(d.At(30, 30), unset);

    sap_window_destroy(w);
}

TEST(SapphireWindowDraw, TitleCentersOnAPaperBox)
{
    /* The title centers in the space between the window boxes on a paper box as high as the bar, the text in
     *  the theme's text colour — ViewMAX 2's black on white whatever the theme (D428). Window at (4,4)
     *  60x40 with only the close box: the free span is x 24..58 (35 wide), the title bar rows 5..21. */
    DrawSurface d;

    sap_window *w = sap_window_create({4, 4, 60, 40}, "A");
    ASSERT_NE(w, nullptr);
    sap_window_set_close(w, true);
    sap_window_show(w, true);

    sap_window_draw(&d.s, w, &d.tf.font, &d.theme, true);

    /* "A" measures 8 wide, so the box is 24 wide (8 pixels of paper each side), centered: x 29..52, and as
     *  high as the bar, rows 5..21, with none of its pattern above or below the title (D439); the 16-pixel
     *  test font centers in the 17 rows. */
    EXPECT_EQ(d.At(29, 5), d.theme.paper);   /* The box's top-left corner. */
    EXPECT_EQ(d.At(52, 21), d.theme.paper);  /* Its bottom-right corner, on the bar's last row. */
    EXPECT_EQ(d.At(40, 21), d.theme.paper);  /* The row under the text. */
    EXPECT_EQ(d.At(37, 5), d.theme.text);    /* The 'A' block's first pixel, centered in the box. */
    EXPECT_EQ(d.At(44, 20), d.theme.text);   /* Its last pixel. */

    sap_window_destroy(w);
}

TEST(SapphireWindowDraw, HiddenAndNullWindowsDrawNothing)
{
    DrawSurface d;

    sap_window *w = sap_window_create({4, 4, 60, 40}, "A");
    ASSERT_NE(w, nullptr);
    sap_window_show(w, false);

    sap_window_draw(&d.s, w, &d.tf.font, &d.theme, true);
    EXPECT_EQ(d.CountNotUnset(), 0);

    sap_window_draw(&d.s, nullptr, &d.tf.font, &d.theme, true);
    EXPECT_EQ(d.CountNotUnset(), 0);

    sap_window_destroy(w);
}

TEST(SapphireWindowDraw, ScrollBarsDrawAtTheWindowsOwnPosition)
{
    /* A surface big enough for a scroll bar's full geometry, and a window away from the origin: the bars must
     *  be drawn at the window's absolute position, not at the content rectangle's window-relative one. */
    constexpr int W = 100, H = 80;
    std::vector<uint8_t> pixels(W * 4 * H, 0x55);
    sap_surface s;
    sap_surface_init(&s, pixels.data(), W * 4, W, H, SAP_PIXEL_RGBA);

    TestFont  tf;
    sap_theme theme = sap_theme_default();

    auto at = [&](int x, int y) {
        const uint8_t *p = &pixels[(size_t)y * W * 4 + (size_t)x * 4];
        return sap_colour{p[0], p[1], p[2], p[3]};
    };

    sap_window *w = sap_window_create({10, 10, 80, 70}, "");
    ASSERT_NE(w, nullptr);
    sap_window_set_vscroll(w, {100, 20, 5});
    sap_window_show(w, true);

    sap_window_draw(&s, w, &tf.font, &theme, true);

    /* The content rectangle is 59x46 at (1,21) in the window's own coordinates; the vertical bar hangs at
     *  its right, at the window's absolute position, x 70..86 rows 31..76. The up arrow's box is raised
     *  inside its outline (D438): highlight top left, shadow bottom right, the corner pixel light again. */
    EXPECT_EQ(at(70, 31), theme.text);
    EXPECT_EQ(at(71, 32), theme.highlight);
    EXPECT_EQ(at(85, 45), theme.shadow);
    EXPECT_EQ(at(85, 46), theme.highlight);
    EXPECT_EQ(at(86, 47), theme.text);

    /* The up and down arrows' glyphs, in the text colour, at their boxes' centres. */
    EXPECT_EQ(at(78, 39), theme.text);
    EXPECT_EQ(at(78, 68), theme.text);

    /* The track below the arrows and the slider on it: 8 of the track's 12 pixels for 20 visible of 100.
     *  The slider stands 2 pixels in from the track's sides, which are lines (D438). */
    auto face  = [&](int x, int y) { return PatternAt(theme.face_pattern, x, y, theme.face_fg, theme.face_bg); };
    auto track = [&](int x, int y) { return PatternAt(theme.track_pattern, x, y, theme.track_fg, theme.track_bg); };
    EXPECT_EQ(at(78, 51), face(78, 51)); /* The slider's face, in the theme's pattern. */
    EXPECT_EQ(at(70, 51), theme.text);   /* The track's left line. */
    EXPECT_EQ(at(71, 51), track(71, 51)); /* The track's pattern beside the slider. */
    EXPECT_EQ(at(72, 51), theme.text);    /* The slider's outline. */
    EXPECT_EQ(at(78, 56), track(78, 56)); /* The track's pattern below the slider. */

    /* The content area is left for the program, and the title bar keeps its background where no bar is. */
    sap_colour unset = {0x55, 0x55, 0x55, 0x55};
    EXPECT_EQ(at(30, 40), unset);
    EXPECT_EQ(at(70, 11), PatternAt(theme.title_pattern, 70, 11, theme.title_fg, theme.title_bg));

    sap_window_destroy(w);
}

TEST(SapphireWindowDraw, MaximizeAndMinimizeBoxes)
{
    /* A surface wide enough for the close, maximize and minimize boxes beside each other and the size box. */
    constexpr int W = 120, H = 60;
    std::vector<uint8_t> pixels(W * 4 * H, 0x55);
    sap_surface s;
    sap_surface_init(&s, pixels.data(), W * 4, W, H, SAP_PIXEL_RGBA);

    TestFont  tf;
    sap_theme theme = sap_theme_default();
    /* The interior assertions name the pattern's background at those pixels, as the old default's half
     * dither gave; pin the pattern so they hold whatever the default theme's face fill is (D454). */
    theme.face_pattern = sap_half;

    auto at = [&](int x, int y) {
        const uint8_t *p = &pixels[(size_t)y * W * 4 + (size_t)x * 4];
        return sap_colour{p[0], p[1], p[2], p[3]};
    };

    sap_window *w = sap_window_create({4, 4, 100, 40}, "");
    ASSERT_NE(w, nullptr);
    sap_window_set_close(w, true);
    sap_window_set_full(w, true);
    sap_window_set_min(w, true);
    sap_window_set_size(w, true);
    sap_window_show(w, true);

    sap_window_draw(&s, w, &tf.font, &theme, true);

    /* The boxes pack from the close box: close at x 5..21, maximize at 22..38, minimize at 39..55, each
     *  17 wide, on the title bar at rows 5..21; the size box at x 84..100 (D407). */
    EXPECT_EQ(at(13, 13), theme.text);    /* The close box's X centre. */
    EXPECT_EQ(at(30, 10), theme.text);    /* The maximize square's top edge. */
    EXPECT_EQ(at(27, 13), theme.text);    /* The maximize square's left edge. */
    EXPECT_EQ(at(30, 13), theme.face_bg); /* Hollow inside the square. */
    EXPECT_EQ(at(47, 16), theme.text);    /* The minimize bar. */
    EXPECT_EQ(at(47, 10), theme.face_bg); /* Above the bar. */
    EXPECT_EQ(at(56, 13), theme.title_bg);/* Title bar right of the minimize box. */

    sap_window_destroy(w);
}

TEST(SapphireWindowDraw, MaximizeBoxShowsRestoreGlyphWhenZoomed)
{
    constexpr int W = 120, H = 60;
    std::vector<uint8_t> pixels(W * 4 * H, 0x55);
    sap_surface s;
    sap_surface_init(&s, pixels.data(), W * 4, W, H, SAP_PIXEL_RGBA);

    TestFont  tf;
    sap_theme theme = sap_theme_default();
    /* As in MaximizeAndMinimizeBoxes: pin the face pattern the interior assertion was written against. */
    theme.face_pattern = sap_half;

    auto at = [&](int x, int y) {
        const uint8_t *p = &pixels[(size_t)y * W * 4 + (size_t)x * 4];
        return sap_colour{p[0], p[1], p[2], p[3]};
    };

    sap_window *w = sap_window_create({4, 4, 100, 40}, "");
    ASSERT_NE(w, nullptr);
    sap_window_set_full(w, true);
    sap_window_show(w, true);

    /* The desktop is the window's own rectangle, so zooming marks it zoomed without moving it. */
    sap_window_set_desktop({4, 4, 100, 40});
    sap_window_zoom(w);

    sap_window_draw(&s, w, &tf.font, &theme, true);

    /* The restore glyph: two squares, the front one filled over the back one (D407). The maximize box is
     *  the first box, at x 5..21, its centre at (13, 13); the back square spans (9,9)..(15,15), the front
     *  one (12,12)..(18,18). */
    EXPECT_EQ(at(11, 9), theme.text);     /* The back square's top edge, left of the front one. */
    EXPECT_EQ(at(15, 12), theme.text);    /* The front square's top edge. */
    EXPECT_EQ(at(14, 13), theme.face_bg); /* Inside the front square, filled over the back one. */
    EXPECT_EQ(at(11, 15), theme.text);    /* The back square's bottom edge, visible left of the front. */

    sap_window_destroy(w);
    sap_window_set_desktop({0, 0, 0, 0});
}

TEST(SapphireWindowDraw, IconifiedWindowDrawsNothing)
{
    DrawSurface d;

    sap_window *w = sap_window_create({4, 4, 60, 40}, "A");
    ASSERT_NE(w, nullptr);
    sap_window_set_close(w, true);
    sap_window_show(w, true);

    /* The host draws the icon itself; the window's own drawing gives nothing (D407). */
    sap_window_iconify(w, {4, 4, 32, 32});
    sap_window_draw(&d.s, w, &d.tf.font, &d.theme, true);
    EXPECT_EQ(d.CountNotUnset(), 0);

    sap_window_destroy(w);
}

TEST(SapphireTreeDraw, ListScrollBarAppearsWhenLinesOverflow)
{
    /* A list whose lines overflow what its height shows takes a vertical scroll bar on its right edge,
     *  drawn as a window's bar: 17 wide, the up and down arrow boxes and the track with its slider
     *  between (D430). List at (10,10) 80x84: the inner height is 80, so 5 lines of 16 show; 12 lines
     *  overflow, and the bar covers x 71..87, y 12..91. */
    constexpr int W = 120, H = 120;
    std::vector<uint8_t> pixels(W * 4 * H, 0x55);
    sap_surface s;
    sap_surface_init(&s, pixels.data(), W * 4, W, H, SAP_PIXEL_RGBA);

    TestFont  tf;
    sap_theme theme = sap_theme_default();

    sap_object root = {0};
    root.kind = SAP_OBJ_BOX;
    root.x = 0; root.y = 0; root.w = W; root.h = H;

    sap_list list = {0};
    list.selected = -1;

    sap_object obj = {0};
    obj.kind  = SAP_OBJ_LIST;
    obj.x = 10; obj.y = 10; obj.w = 80; obj.h = 84;
    obj.text  = "a\nb\nc\nd\ne\nf\ng\nh\ni\nj\nk\nl";
    obj.value = (uintptr_t)&list;

    root.child = &obj;
    root.last  = &obj;

    sap_tree_draw(&s, &tf.font, &theme, &root, 0, 0);

    auto at = [&](int x, int y) {
        const uint8_t *p = &pixels[(size_t)y * W * 4 + (size_t)x * 4];
        return sap_colour{p[0], p[1], p[2], p[3]};
    };

    EXPECT_EQ(at(71, 12), theme.text);       /* The up arrow box's outline (D438). */
    EXPECT_EQ(at(72, 13), theme.highlight);  /* Its top-left, light edge. */
    EXPECT_EQ(at(87, 91), theme.text);       /* The down arrow box's outline. */
    EXPECT_EQ(at(86, 89), theme.shadow);     /* Its right, dark edge. */
    EXPECT_EQ(at(73, 29), theme.text);       /* The slider's outline, at the track's top for top = 0. */
    EXPECT_EQ(at(74, 30), theme.highlight);  /* The slider's top-left, light edge. */
}

TEST(SapphireTreeDraw, ListScrollBarDisappearsWhenLinesFit)
{
    /* The same list with lines that fit shows no bar: its right edge stays the paper of its fill (D430). */
    constexpr int W = 120, H = 120;
    std::vector<uint8_t> pixels(W * 4 * H, 0x55);
    sap_surface s;
    sap_surface_init(&s, pixels.data(), W * 4, W, H, SAP_PIXEL_RGBA);

    TestFont  tf;
    sap_theme theme = sap_theme_default();

    sap_object root = {0};
    root.kind = SAP_OBJ_BOX;
    root.x = 0; root.y = 0; root.w = W; root.h = H;

    sap_list list = {0};
    list.selected = -1;

    sap_object obj = {0};
    obj.kind  = SAP_OBJ_LIST;
    obj.x = 10; obj.y = 10; obj.w = 80; obj.h = 84;
    obj.text  = "a\nb\nc";
    obj.value = (uintptr_t)&list;

    root.child = &obj;
    root.last  = &obj;

    sap_tree_draw(&s, &tf.font, &theme, &root, 0, 0);

    auto at = [&](int x, int y) {
        const uint8_t *p = &pixels[(size_t)y * W * 4 + (size_t)x * 4];
        return sap_colour{p[0], p[1], p[2], p[3]};
    };

    EXPECT_EQ(at(71, 12), theme.paper);
    EXPECT_EQ(at(87, 91), theme.paper);
}

TEST(SapphireControl, ListGeometryHelpers)
{
    /* The geometry the list's drawing and its input agree on (D430). */
    EXPECT_EQ(sap_list_line_count(nullptr), 0);
    EXPECT_EQ(sap_list_line_count("a"), 1);
    EXPECT_EQ(sap_list_line_count("a\nb\nc"), 3);

    EXPECT_EQ(sap_list_visible(84, 16), 5);
    EXPECT_EQ(sap_list_visible(20, 16), 1);  /* At least one line shows. */

    EXPECT_EQ(sap_list_scroll_w(12, 5), SAP_LIST_SCROLL_W);
    EXPECT_EQ(sap_list_scroll_w(5, 5), 0);
    EXPECT_EQ(sap_list_scroll_w(3, 5), 0);
}

TEST(SapphireControl, VScrollBarPartAt)
{
    /* The parts of a vertical bar 17 wide and 80 tall: the arrow boxes, the track's pages and the
     *  slider (D430). The track is rows 17..62, 46 long; for 12 lines, 5 visible, the slider is
     *  46*5/12 = 19 long. */
    sap_rect   bar = {0, 0, 17, 80};
    sap_scroll s   = {12, 5, 0};

    EXPECT_EQ(sap_vscrollbar_part_at(bar, s, 5), SAP_PART_UP);
    EXPECT_EQ(sap_vscrollbar_part_at(bar, s, 70), SAP_PART_DOWN);
    EXPECT_EQ(sap_vscrollbar_part_at(bar, s, 20), SAP_PART_VSLIDER);     /* ty 3, inside 0..18. */
    EXPECT_EQ(sap_vscrollbar_part_at(bar, s, 50), SAP_PART_PAGE_DOWN);   /* ty 33, past the slider. */

    /* With first = 5 the slider starts at ty 19, leaving a page-up part above it. */
    sap_scroll scrolled = {12, 5, 5};
    EXPECT_EQ(sap_vscrollbar_part_at(bar, scrolled, 17), SAP_PART_PAGE_UP);
    EXPECT_EQ(sap_vscrollbar_part_at(bar, scrolled, 40), SAP_PART_VSLIDER);
}

TEST(SapphireTreeDraw, SecretFieldDrawsStarsNotText)
{
    /* A secret field shows a star per character, as CONFIGURE does, and never its text (D431). The test
     *  font draws 'A' and '*' as filled blocks and 'B' as blank, so the text "BA" would leave the first
     *  cell empty while two stars fill both. Field at (4,4) 40x20: the text starts at x 7, row 6, in
     *  8-pixel cells, and the focused cursor bar follows the last star. */
    DrawSurface t;

    for(int row = 0; row < 16; row++) t.tf.data['*' * 16 + row] = 0xFF;

    sap_field field;
    sap_field_set(&field, "BA", 80);

    sap_object root = {0};
    root.kind = SAP_OBJ_BOX;
    root.x = 0; root.y = 0; root.w = 64; root.h = 48;

    sap_object obj = {0};
    obj.kind  = SAP_OBJ_FIELD;
    obj.x = 4; obj.y = 4; obj.w = 40; obj.h = 20;
    obj.value = (uintptr_t)&field;
    obj.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EDITABLE | SAP_OBJ_FLAG_SECRET;
    obj.state = SAP_OBJ_STATE_FOCUSED;

    root.child = &obj;
    root.last  = &obj;

    sap_tree_draw(&t.s, &t.tf.font, &t.theme, &root, 0, 0);

    EXPECT_EQ(t.At(10, 12), t.theme.text);   /* The first star, where 'B' would leave paper. */
    EXPECT_EQ(t.At(20, 12), t.theme.text);   /* The second star. */
    EXPECT_EQ(t.At(23, 12), t.theme.text);   /* The cursor bar after both stars. */
    EXPECT_EQ(t.At(24, 12), t.theme.paper);  /* The bar is one pixel wide. */
}

TEST(SapphireTreeDraw, PlainFieldDrawsItsText)
{
    /* The same field without the secret flag draws its text: "BA" leaves the first cell blank and fills
     *  the second with 'A' (D431). */
    DrawSurface t;

    sap_field field;
    sap_field_set(&field, "BA", 80);

    sap_object root = {0};
    root.kind = SAP_OBJ_BOX;
    root.x = 0; root.y = 0; root.w = 64; root.h = 48;

    sap_object obj = {0};
    obj.kind  = SAP_OBJ_FIELD;
    obj.x = 4; obj.y = 4; obj.w = 40; obj.h = 20;
    obj.value = (uintptr_t)&field;
    obj.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EDITABLE;

    root.child = &obj;
    root.last  = &obj;

    sap_tree_draw(&t.s, &t.tf.font, &t.theme, &root, 0, 0);

    EXPECT_EQ(t.At(10, 12), t.theme.paper);  /* 'B' is blank in the test font. */
    EXPECT_EQ(t.At(20, 12), t.theme.text);   /* 'A' is a filled block. */
}

TEST(SapphireControl, ScrollBarArrowsPointTheRightWay)
{
    /* The scroll bars' arrows point the way their box asks: up and down in a vertical bar, left and
     *  right in a horizontal one (D432). The face is solid paper here, so every interior pixel that is
     *  not the arrow is paper and every arrow pixel is the text colour. Vertical bar at (10,10) 17x80:
     *  the up box is (10,10) 17x17 with its arrow rows 15..18, the down box (10,73) with rows 81..84.
     *  Horizontal bar at (10,95) 80x17: the left box (10,95) with arrow columns 15..18, the right box
     *  (73,95) with columns 81..84. */
    constexpr int W = 120, H = 120;
    std::vector<uint8_t> pixels(W * 4 * H, 0x55);
    sap_surface s;
    sap_surface_init(&s, pixels.data(), W * 4, W, H, SAP_PIXEL_RGBA);

    sap_theme theme = sap_theme_default();
    theme.face_pattern = sap_solid;
    theme.face_fg = theme.face_bg = theme.paper;

    sap_draw_vscrollbar(&s, {10, 10, 17, 80}, &theme, {12, 5, 0});
    sap_draw_hscrollbar(&s, {10, 95, 80, 17}, &theme, {12, 5, 0});

    auto at = [&](int x, int y) {
        const uint8_t *p = &pixels[(size_t)y * W * 4 + (size_t)x * 4];
        return sap_colour{p[0], p[1], p[2], p[3]};
    };

    /* The up arrow: a single pixel at the top row, seven at the bottom row. */
    EXPECT_EQ(at(18, 15), theme.text);
    EXPECT_EQ(at(17, 15), theme.paper);
    EXPECT_EQ(at(19, 15), theme.paper);
    EXPECT_EQ(at(15, 18), theme.text);
    EXPECT_EQ(at(21, 18), theme.text);
    EXPECT_EQ(at(14, 18), theme.paper);

    /* The down arrow: seven at the top row, a single pixel at the bottom row. */
    EXPECT_EQ(at(15, 81), theme.text);
    EXPECT_EQ(at(21, 81), theme.text);
    EXPECT_EQ(at(18, 84), theme.text);
    EXPECT_EQ(at(17, 84), theme.paper);
    EXPECT_EQ(at(19, 84), theme.paper);

    /* The left arrow: a single pixel at the left column, seven at the right column. */
    EXPECT_EQ(at(15, 103), theme.text);
    EXPECT_EQ(at(15, 102), theme.paper);
    EXPECT_EQ(at(15, 104), theme.paper);
    EXPECT_EQ(at(18, 100), theme.text);
    EXPECT_EQ(at(18, 106), theme.text);

    /* The right arrow: seven at the left column, a single pixel at the right column. */
    EXPECT_EQ(at(81, 100), theme.text);
    EXPECT_EQ(at(81, 106), theme.text);
    EXPECT_EQ(at(84, 103), theme.text);
    EXPECT_EQ(at(84, 102), theme.paper);
    EXPECT_EQ(at(84, 104), theme.paper);
}

} // namespace




/* ----- Combo boxes (D490). */

TEST(SapphireCombo, FindsItsLines)
{
    const char *text = "Small\nMedium\n\nLarge";
    size_t      n    = 99;

    EXPECT_EQ(std::string(sap_combo_line(text, 0, &n), n), "Small");
    EXPECT_EQ(std::string(sap_combo_line(text, 1, &n), n), "Medium");
    EXPECT_EQ(std::string(sap_combo_line(text, 2, &n), n), "");
    EXPECT_EQ(std::string(sap_combo_line(text, 3, &n), n), "Large");
    EXPECT_EQ(sap_combo_line(text, 4, &n), nullptr);
    EXPECT_EQ(n, 0u);
    EXPECT_EQ(sap_combo_line(text, -1, &n), nullptr);
    EXPECT_EQ(sap_combo_line(nullptr, 0, &n), nullptr);

    EXPECT_EQ(sap_combo_find(text, "Medium"), 1);
    EXPECT_EQ(sap_combo_find(text, "Large"), 3);
    EXPECT_EQ(sap_combo_find(text, "Med"), -1);
    EXPECT_EQ(sap_combo_find(text, "medium"), -1);
    EXPECT_EQ(sap_combo_find(nullptr, "Medium"), -1);
}

TEST(SapphireCombo, ArrowsChooseALine)
{
    const char *text = "Small\nMedium\nLarge";
    sap_combo   c    = {};

    c.selected = -1;

    EXPECT_TRUE(sap_combo_key(&c, text, false, 0x5000, 0)); /* Down: from none, the first. */
    EXPECT_EQ(c.selected, 0);
    EXPECT_TRUE(sap_combo_key(&c, text, false, 0x4800, 0)); /* Up stops at the first. */
    EXPECT_EQ(c.selected, 0);
    sap_combo_key(&c, text, false, 0x5000, 0);
    sap_combo_key(&c, text, false, 0x5000, 0);
    sap_combo_key(&c, text, false, 0x5000, 0);              /* Down stops at the last. */
    EXPECT_EQ(c.selected, 2);
    EXPECT_TRUE(sap_combo_key(&c, text, false, 0x4700, 0)); /* Home. */
    EXPECT_EQ(c.selected, 0);
    EXPECT_TRUE(sap_combo_key(&c, text, false, 0x4F00, 0)); /* End. */
    EXPECT_EQ(c.selected, 2);
    EXPECT_FALSE(sap_combo_key(&c, text, false, 0x3B00, 0)); /* F1 is not its key. */
}

TEST(SapphireCombo, ALetterGoesToTheNextLineThatStartsWithIt)
{
    const char *text = "Mono\nSmall\nMedium\nLarge\nmini";
    sap_combo   c    = {};

    c.selected = -1;

    sap_combo_key(&c, text, false, 0x326D, 0); /* m */
    EXPECT_EQ(c.selected, 0);
    sap_combo_key(&c, text, false, 0x324D, 0); /* M */
    EXPECT_EQ(c.selected, 2);
    sap_combo_key(&c, text, false, 0x326D, 0);
    EXPECT_EQ(c.selected, 4);
    sap_combo_key(&c, text, false, 0x326D, 0); /* Round to the first again. */
    EXPECT_EQ(c.selected, 0);
    EXPECT_TRUE(sap_combo_key(&c, text, false, 0x2C7A, 0)); /* z: no line, nothing moves. */
    EXPECT_EQ(c.selected, 0);
}

TEST(SapphireCombo, AnEditableOneTakesTextAndFollowsIt)
{
    const char *text = "Ab\nAbc";
    sap_combo   c    = {};

    c.selected = -1;
    sap_field_set(&c.field, "", 10);

    sap_combo_key(&c, text, true, 0x1E41, 0); /* A */
    EXPECT_EQ(c.selected, -1);
    sap_combo_key(&c, text, true, 0x3062, 0); /* b */
    EXPECT_STREQ(c.field.text, "Ab");
    EXPECT_EQ(c.selected, 0);                 /* The text is the first line now. */
    sap_combo_key(&c, text, true, 0x2E63, 0); /* c */
    EXPECT_EQ(c.selected, 1);
    sap_combo_key(&c, text, true, 0x2D78, 0); /* x */
    EXPECT_STREQ(c.field.text, "Abcx");
    EXPECT_EQ(c.selected, -1);

    /* Down chooses the first line and puts it in the field, the cursor at its end. */
    EXPECT_TRUE(sap_combo_key(&c, text, true, 0x5000, 0));
    EXPECT_EQ(c.selected, 0);
    EXPECT_STREQ(c.field.text, "Ab");
    EXPECT_EQ(c.field.length, 2);
    EXPECT_EQ(c.field.cursor, 2);

    /* Home is the field's: it moves the cursor, not the choice. */
    EXPECT_TRUE(sap_combo_key(&c, text, true, 0x4700, 0));
    EXPECT_EQ(c.field.cursor, 0);
    EXPECT_EQ(c.selected, 0);
}

TEST(SapphireCombo, ChoosingALineCutsItToTheFieldsLength)
{
    sap_combo c = {};

    sap_field_set(&c.field, "", 3);

    EXPECT_TRUE(sap_combo_select(&c, "Medium\nLarge", 0, true));
    EXPECT_STREQ(c.field.text, "Med");
    EXPECT_EQ(c.selected, 0);
    EXPECT_FALSE(sap_combo_select(&c, "Medium\nLarge", 0, true)); /* Nothing changes the second time. */
    EXPECT_FALSE(sap_combo_select(&c, "Medium\nLarge", 2, true)); /* No such line. */
    EXPECT_EQ(c.selected, 0);

    /* A field never set takes the longest text a field holds. */
    sap_combo d = {};

    EXPECT_TRUE(sap_combo_select(&d, "Medium\nLarge", 1, true));
    EXPECT_STREQ(d.field.text, "Large");
    EXPECT_EQ(d.field.max, 79);
}

TEST(SapphireCombo, TheListDropsUnderItOrAboveWhenTheScreenEnds)
{
    sap_combo c = {};

    EXPECT_EQ(sap_combo_visible(&c, 3), 3);
    EXPECT_EQ(sap_combo_visible(&c, 20), SAP_COMBO_ROWS);
    EXPECT_EQ(sap_combo_visible(&c, 0), 1);
    c.rows = 4;
    EXPECT_EQ(sap_combo_visible(&c, 20), 4);

    sap_rect control = {100, 50, 120, 20};
    sap_rect under   = sap_combo_drop_rect(control, 3, 16, 400);

    EXPECT_EQ(under.x, 100);
    EXPECT_EQ(under.y, 69); /* Its top outline on the control's bottom one. */
    EXPECT_EQ(under.w, 120);
    EXPECT_EQ(under.h, 3 * 16 + 4);

    sap_rect low   = {100, 370, 120, 20};
    sap_rect above = sap_combo_drop_rect(low, 3, 16, 400);

    EXPECT_EQ(above.y + above.h - 1, 370); /* Its bottom outline on the control's top one. */

    /* With no room above either, it stays under. */
    sap_rect tight = {0, 10, 120, 20};

    EXPECT_EQ(sap_combo_drop_rect(tight, 8, 16, 100).y, 29);
}

TEST(SapphireCombo, FindsTheLineUnderThePointer)
{
    sap_rect r = {10, 20, 100, 3 * 16 + 4};

    /* Three lines that fit: no scroll bar, the whole width chooses. */
    EXPECT_EQ(sap_combo_drop_bar(r, 3, 16).w, 0);
    EXPECT_EQ(sap_combo_drop_at(r, 3, 0, 16, 11, 22), 0);
    EXPECT_EQ(sap_combo_drop_at(r, 3, 0, 16, 108, 22 + 16), 1);
    EXPECT_EQ(sap_combo_drop_at(r, 3, 0, 16, 50, 22 + 47), 2);
    EXPECT_EQ(sap_combo_drop_at(r, 3, 0, 16, 10, 30), -1);  /* The outline. */
    EXPECT_EQ(sap_combo_drop_at(r, 3, 0, 16, 109, 30), -1);
    EXPECT_EQ(sap_combo_drop_at(r, 3, 0, 16, 50, 21), -1);
    EXPECT_EQ(sap_combo_drop_at(r, 3, 0, 16, 50, 70), -1);
    EXPECT_EQ(sap_combo_drop_at(r, 2, 0, 16, 50, 22 + 40), -1); /* Below the last line. */

    /* Ten lines scrolled to the fourth: a bar at the right, which chooses nothing. */
    sap_rect bar = sap_combo_drop_bar(r, 10, 16);

    EXPECT_EQ(bar.w, SAP_LIST_SCROLL_W);
    EXPECT_EQ(bar.x + bar.w, r.x + r.w - 1);
    EXPECT_EQ(bar.y, r.y + 1);
    EXPECT_EQ(bar.h, r.h - 2);
    EXPECT_EQ(sap_combo_drop_at(r, 10, 3, 16, 50, 22), 3);
    EXPECT_EQ(sap_combo_drop_at(r, 10, 3, 16, bar.x - 1, 22 + 16), 4);
    EXPECT_EQ(sap_combo_drop_at(r, 10, 3, 16, bar.x, 22 + 16), -1);
}

TEST(SapphireTreeDraw, ComboShowsItsChosenLineAndItsButton)
{
    /* A combo box 60 wide and 20 high at 2,2 with the 8x16 test font, whose only glyph is 'A', a block:
     * the well ends at x = 45, the column it shares with the button, which is 17 wide to x = 61. */
    DrawSurface t;
    sap_combo   c = {};

    c.selected = 1;

    sap_object obj = {};
    obj.kind  = SAP_OBJ_COMBO;
    obj.flags = SAP_OBJ_FLAG_SELECTABLE;
    obj.x = 2; obj.y = 2; obj.w = 60; obj.h = 20;
    obj.text  = "b\nA\nc";
    obj.value = (uintptr_t)&c;

    sap_tree_draw(&t.s, &t.tf.font, &t.theme, &obj, 0, 0);

    EXPECT_EQ(t.At(2, 2), t.theme.text);          /* The well's outline. */
    EXPECT_EQ(t.At(45, 10), t.theme.text);        /* The column between the well and the button. */
    EXPECT_EQ(t.At(61, 21), t.theme.text);        /* The button's outline. */
    EXPECT_EQ(t.At(46, 3), t.theme.highlight);    /* The button's light edge: it is raised. */
    EXPECT_EQ(t.At(5, 4), t.theme.text);          /* The chosen line, "A", from x = 5, y = 4. */
    EXPECT_EQ(t.At(12, 19), t.theme.text);
    EXPECT_EQ(t.At(13, 10), t.theme.paper);       /* And nothing after it. */

    /* The arrow: seven pixels at its top row, one at its fourth, in the middle of the button. */
    int ax = 45 + (17 - 7) / 2, ay = 2 + (20 - 4) / 2;

    EXPECT_EQ(t.At(ax, ay), t.theme.text);
    EXPECT_EQ(t.At(ax + 6, ay), t.theme.text);
    EXPECT_EQ(t.At(ax + 3, ay + 3), t.theme.text);
    EXPECT_FALSE(t.At(ax + 2, ay + 3) == t.theme.text);
    EXPECT_FALSE(t.At(ax - 1, ay) == t.theme.text);

    /* With another line chosen the well is empty. */
    DrawSurface u;

    c.selected = 0;
    sap_tree_draw(&u.s, &u.tf.font, &u.theme, &obj, 0, 0);
    EXPECT_EQ(u.At(5, 4), u.theme.paper);
}

TEST(SapphireTreeDraw, AnEditableComboShowsItsTextAndCursor)
{
    DrawSurface t;
    sap_combo   c = {};

    c.selected = -1;
    sap_field_set(&c.field, "A", 10);

    sap_object obj = {};
    obj.kind  = SAP_OBJ_COMBO;
    obj.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EDITABLE;
    obj.state = SAP_OBJ_STATE_FOCUSED;
    obj.x = 2; obj.y = 2; obj.w = 60; obj.h = 20;
    obj.text  = "b\nc";
    obj.value = (uintptr_t)&c;

    sap_tree_draw(&t.s, &t.tf.font, &t.theme, &obj, 0, 0);

    EXPECT_EQ(t.At(5, 4), t.theme.text);    /* The text typed, which is none of the lines. */
    EXPECT_EQ(t.At(13, 4), t.theme.text);   /* The cursor, after its one character. */
    EXPECT_EQ(t.At(14, 4), t.theme.paper);
}

TEST(SapphireTreeDraw, ADisabledComboIsDimmed)
{
    DrawSurface t;
    sap_combo   c = {};

    sap_object obj = {};
    obj.kind  = SAP_OBJ_COMBO;
    obj.state = SAP_OBJ_STATE_DISABLED;
    obj.x = 2; obj.y = 2; obj.w = 60; obj.h = 20;
    obj.text  = "A";
    obj.value = (uintptr_t)&c;

    sap_tree_draw(&t.s, &t.tf.font, &t.theme, &obj, 0, 0);

    EXPECT_EQ(t.At(5, 4), t.theme.shadow);                              /* Its line. */
    EXPECT_EQ(t.At(45 + (17 - 7) / 2, 2 + (20 - 4) / 2), t.theme.shadow); /* Its arrow. */
}

TEST(SapphireComboDrop, DrawsItsLinesAndMarksOne)
{
    /* Two lines of the 8x16 test font in a list 60 wide at 2,2: the second is the marked one. */
    DrawSurface t;
    sap_rect    r = {2, 2, 60, 2 * 16 + 4};

    sap_combo_drop_draw(&t.s, &t.tf.font, &t.theme, r, "A\nA", 0, 1);

    EXPECT_EQ(t.At(2, 2), t.theme.text);                 /* The outline. */
    EXPECT_EQ(t.At(61, 2 + r.h - 1), t.theme.text);
    EXPECT_EQ(t.At(3, 3), t.theme.paper);                /* Paper inside it. */
    EXPECT_EQ(t.At(6, 4), t.theme.text);                 /* The first line's "A", from x = 6, y = 4. */
    EXPECT_EQ(t.At(6, 4 + 16), t.theme.text);            /* The second's. */
    EXPECT_EQ(t.At(20, 6), t.theme.paper);               /* The first line is not marked. */

    /* The marked line is filled with the title's pattern, in one of its two colours. */
    sap_colour mark = t.At(40, 4 + 16);

    EXPECT_TRUE(mark == t.theme.title_fg || mark == t.theme.title_bg);
}

TEST(SapphireComboDrop, HasAScrollBarWhenItsLinesDoNotFit)
{
    DrawSurface t;
    sap_rect    r = {2, 2, 60, 2 * 16 + 4};

    sap_combo_drop_draw(&t.s, &t.tf.font, &t.theme, r, "a\nb\nc\nd\ne", 1, -1);

    sap_rect bar = sap_combo_drop_bar(r, 5, 16);

    EXPECT_EQ(t.At(bar.x, bar.y), t.theme.text);            /* The up arrow box's outline. */
    EXPECT_EQ(t.At(bar.x + 1, bar.y + 1), t.theme.highlight);
}

/* ----- Radio groups. */

namespace
{

/** A box holding two radio groups of three, as WRITE's Page Format dialog has them, with the first of each checked. */
struct RadioGroups
{
    sap_object box  = {};
    sap_object r[6] = {};

    RadioGroups()
    {
        box.child = &r[0];

        for(int i = 0; i < 6; i++)
        {
            r[i].kind  = SAP_OBJ_RADIO;
            r[i].flags = SAP_OBJ_FLAG_SELECTABLE | (i % 3 == 0 ? SAP_OBJ_FLAG_RADIO_GROUP : 0);
            r[i].next  = i < 5 ? &r[i + 1] : NULL;
        }

        box.last   = &r[5];
        r[0].state = SAP_OBJ_STATE_CHECKED;
        r[3].state = SAP_OBJ_STATE_CHECKED;
    }

    bool Checked(int i) const { return r[i].state & SAP_OBJ_STATE_CHECKED; }
};

}  // namespace

TEST(SapphireRadio, SelectingInTheFirstGroupLeavesTheSecond)
{
    RadioGroups g;

    sap_radio_select(&g.box, &g.r[1]);

    EXPECT_FALSE(g.Checked(0));
    EXPECT_TRUE(g.Checked(1));
    EXPECT_TRUE(g.Checked(3));
}

/* The first radio of a later group starts that group: the group before it is left alone. */
TEST(SapphireRadio, SelectingTheFirstOfALaterGroupLeavesTheGroupBefore)
{
    RadioGroups g;

    sap_radio_select(&g.box, &g.r[5]);
    sap_radio_select(&g.box, &g.r[3]);

    EXPECT_TRUE(g.Checked(0));
    EXPECT_TRUE(g.Checked(3));
    EXPECT_FALSE(g.Checked(4));
    EXPECT_FALSE(g.Checked(5));
}

TEST(SapphireRadio, SelectingTheLastOfALaterGroupClearsItsFirst)
{
    RadioGroups g;

    sap_radio_select(&g.box, &g.r[5]);

    EXPECT_TRUE(g.Checked(0));
    EXPECT_FALSE(g.Checked(3));
    EXPECT_TRUE(g.Checked(5));
}
