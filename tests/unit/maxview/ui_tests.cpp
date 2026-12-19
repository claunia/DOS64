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
 * @file ui_tests.cpp
 * @brief Unit tests for MAXVIEW's menus, windows, text fields and list boxes: labels, layout, hit tests, sliders,
 *        editing and choosing.
 */

#include <deque>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "schemes.h"
#include "ui.h"

namespace
{

// The events a test gives the dialogs, in turn.
std::deque<event> events;

}  // namespace

extern "C" void input_next(event *e, unsigned milliseconds)
{
    (void)milliseconds;
    *e = event{};

    if(events.empty()) return;

    *e = events.front();
    events.pop_front();
}

namespace
{

TEST(MaxviewUi, Labels)
{
    char text[32];
    int  underline;

    EXPECT_EQ(ui_label("&File", text, sizeof(text), &underline), 4u);
    EXPECT_STREQ(text, "File");
    EXPECT_EQ(underline, 0);
    EXPECT_EQ(ui_label("E&xit to DOS", text, sizeof(text), &underline), 11u);
    EXPECT_EQ(underline, 1);
    EXPECT_EQ(ui_label("Fish && Chips", text, sizeof(text), &underline), 12u);
    EXPECT_STREQ(text, "Fish & Chips");
    EXPECT_EQ(underline, -1);

    EXPECT_EQ(ui_mnemonic("E&xit"), 'X');
    EXPECT_EQ(ui_mnemonic("None"), 0);
    EXPECT_EQ(ui_label_width("&Options"), 56);
}

TEST(MaxviewUi, AltLetters)
{
    EXPECT_EQ(ui_alt_letter(0x2100, 0), 'F');  // Alt+F: its scan code, no character.
    EXPECT_EQ(ui_alt_letter(0x1000, 0), 'Q');
    EXPECT_EQ(ui_alt_letter(0x3200, 0), 'M');
    EXPECT_EQ(ui_alt_letter(0x2166, 0), 0);  // A plain f.
    EXPECT_EQ(ui_alt_letter(0x2166, INPUT_ALT), 'F');
    EXPECT_EQ(ui_alt_letter(0x3B00, 0), 0);  // F1.
}

ui_item items[] = {
    {"&Open", 1,  true},
    {nullptr, 0, false},
    {"E&xit", 2,  true}
};
ui_menu menus[] = {
    {   "&File", items, 3},
    {   "&View", items, 3},
    {"&MAXVIEW", items, 3}
};
ui_menubar bar = {menus, 3, 2, 640};

TEST(MaxviewUi, MenuBarLayout)
{
    gfx_rect file = ui_menubar_title(&bar, 0), view = ui_menubar_title(&bar, 1), own = ui_menubar_title(&bar, 2);

    EXPECT_EQ(file.x, 4);
    EXPECT_EQ(file.w, 4 * 8 + 8);
    EXPECT_GT(view.x, file.x + file.w);
    EXPECT_EQ(own.x + own.w, 640 - 4);  // At the right end.

    EXPECT_EQ(ui_menubar_at(&bar, file.x + 2, 5), 0);
    EXPECT_EQ(ui_menubar_at(&bar, own.x + 2, 5), 2);
    EXPECT_EQ(ui_menubar_at(&bar, 300, 5), -1);
    EXPECT_EQ(ui_menubar_find(&bar, 'V'), 1);
    EXPECT_EQ(ui_menubar_find(&bar, 'Z'), -1);
}

TEST(MaxviewUi, MenusAndTheirItems)
{
    gfx_rect box = ui_menu_box(&bar, 0);

    EXPECT_EQ(box.y, UI_MENU_HEIGHT - 1);
    EXPECT_EQ(box.h, 3 * UI_LINE + 4);

    gfx_rect exit = ui_menu_item_rect(&bar, 0, 2);

    EXPECT_EQ(ui_menu_item_at(&bar, 0, exit.x + 3, exit.y + 3), 2);
    EXPECT_EQ(ui_menu_item_at(&bar, 0, box.x + box.w + 5, exit.y), -1);

    // A menu at the right end stays on the screen.
    gfx_rect own = ui_menu_box(&bar, 2);

    EXPECT_LE(own.x + own.w, 640);
}

TEST(MaxviewUi, Sliders)
{
    int start, length;

    ui_slider(100, {10, 10, 0}, &start, &length);
    EXPECT_EQ(start, 0);
    EXPECT_EQ(length, 100);

    ui_slider(100, {40, 10, 0}, &start, &length);
    EXPECT_EQ(length, 25);
    EXPECT_EQ(start, 0);

    ui_slider(100, {40, 10, 30}, &start, &length);
    EXPECT_EQ(start + length, 100);

    ui_slider(100, {10000, 10, 0}, &start, &length);
    EXPECT_EQ(length, 8);  // Never too small to take.

    // Dragging the slider gives back the lines it shows.
    for(int first = 0; first <= 30; first++)
    {
        ui_slider(100, {40, 10, first}, &start, &length);
        EXPECT_EQ(ui_slider_first(100, {40, 10, 0}, start), first);
    }
}

TEST(MaxviewUi, WindowParts)
{
    ui_window w{};

    w.r      = {16, 25, 608, 216};
    w.title  = "Drive C:";
    w.info   = "0 folder(s).";
    w.active = w.close = w.resize = w.vbar = true;
    w.v                                    = {40, 10, 0};

    gfx_rect c = ui_window_content(&w);

    EXPECT_EQ(c.x, 17);
    EXPECT_EQ(c.y, 25 + 1 + 17 + 1 + 17 + 1);
    EXPECT_EQ(c.x + c.w, 16 + 608 - 1 - 17);

    EXPECT_EQ(ui_window_part(&w, 20, 30), UI_CLOSE);
    EXPECT_EQ(ui_window_part(&w, 620, 30), UI_RESIZE);
    EXPECT_EQ(ui_window_part(&w, 300, 30), UI_TITLE);
    EXPECT_EQ(ui_window_part(&w, 300, 50), UI_INFO);
    EXPECT_EQ(ui_window_part(&w, 300, 150), UI_CONTENT);
    EXPECT_EQ(ui_window_part(&w, 615, c.y + 3), UI_UP);
    EXPECT_EQ(ui_window_part(&w, 615, c.y + c.h - 3), UI_DOWN);
    EXPECT_EQ(ui_window_part(&w, 615, c.y + 17 + 3), UI_VSLIDER);
    EXPECT_EQ(ui_window_part(&w, 615, c.y + c.h - 17 - 3), UI_PAGE_DOWN);
    EXPECT_EQ(ui_window_part(&w, 5, 30), UI_NOWHERE);
}

TEST(MaxviewUi, TextFields)
{
    ui_field f;

    ui_field_set(&f, "AUTOEXEC.BAT", 12);
    EXPECT_EQ(f.cursor, 12);

    EXPECT_TRUE(ui_field_key(&f, 0x0E08, 0));  // Backspace.
    EXPECT_STREQ(f.text, "AUTOEXEC.BA");
    EXPECT_TRUE(ui_field_key(&f, 0x4700, 0));  // Home.
    EXPECT_TRUE(ui_field_key(&f, 0x5300, 0));  // Delete.
    EXPECT_STREQ(f.text, "UTOEXEC.BA");
    EXPECT_TRUE(ui_field_key(&f, 0x1E41, 0));  // A.
    EXPECT_STREQ(f.text, "AUTOEXEC.BA");
    EXPECT_EQ(f.cursor, 1);

    ui_field_key(&f, 0x4F00, 0);  // End.
    ui_field_key(&f, 0x3054, 0);  // T, at the end.
    EXPECT_STREQ(f.text, "AUTOEXEC.BAT");
    ui_field_key(&f, 0x2D58, 0);  // X: the field is full.
    EXPECT_STREQ(f.text, "AUTOEXEC.BAT");

    EXPECT_TRUE(ui_field_key(&f, 0x0E7F, INPUT_CTRL));  // Ctrl+Backspace empties it.
    EXPECT_STREQ(f.text, "");
    EXPECT_FALSE(ui_field_key(&f, 0x0F09, 0));  // Tab is the dialog's.
    EXPECT_FALSE(ui_field_key(&f, 0x2100, INPUT_ALT));
}

struct Dialogs : ::testing::Test
{
    std::vector<uint8_t> pixels  = std::vector<uint8_t>(640 * 480);
    std::vector<uint8_t> glyphs  = std::vector<uint8_t>(256 * 16);
    gfx_surface          surface = {};
    gfx_font             font    = {16, glyphs.data()};
    ui                   u       = {};

    void SetUp() override
    {
        gfx_init(&surface, pixels.data(), 640, 640, 480);
        u = {&surface, &font, ui_default_theme(), false, nullptr};
        events.clear();
    }

    static void Key(uint16_t key)
    {
        event e{};
        e.kind = EVENT_KEY;
        e.key  = key;
        events.push_back(e);
    }
};

TEST_F(Dialogs, ListBoxKeys)
{
    const char *names[30];
    std::string text[30];

    for(int i = 0; i < 30; i++)
    {
        text[i]  = "LINE" + std::to_string(i);
        names[i] = text[i].c_str();
    }

    ui_control controls[] = {
        {UI_LIST, 8, 8, 200, 2 + 5 * UI_LINE, nullptr, -1, 0, 0, nullptr, names, 30, 0},
        {UI_BUTTON, 20, 100, 64, 20, "&OK", 0, UI_DEFAULT, 0},
    };
    ui_dialog d = {"Test", 240, 130, controls, 2, nullptr};

    // The list has the focus: End goes to the last line, Up one back, Enter chooses OK.
    Key(0x4F00);
    Key(0x4800);
    Key(0x1C0D);
    EXPECT_EQ(ui_dialog_run(&u, &d), 1);
    EXPECT_EQ(controls[0].value, 28);
    EXPECT_EQ(controls[0].top, 25);  // The last five lines are shown.

    // Home, then Page Down: a page of five lines on.
    Key(0x4700);
    Key(0x5100);
    Key(0x1C0D);
    EXPECT_EQ(ui_dialog_run(&u, &d), 1);
    EXPECT_EQ(controls[0].value, 5);
    EXPECT_EQ(controls[0].top, 1);

    // Up from the first line stays there; Esc gives -1.
    Key(0x4700);
    Key(0x4800);
    Key(0x011B);
    EXPECT_EQ(ui_dialog_run(&u, &d), -1);
    EXPECT_EQ(controls[0].value, 0);
    EXPECT_EQ(controls[0].top, 0);
}

TEST_F(Dialogs, ColorSchemesPreviewAndChoose)
{
    scheme_list l;
    ui_theme    color = u.theme;

    schemes_defaults(&l);

    // Down previews LCD/Plasma; Esc gives the theme back and changes nothing.
    Key(0x5000);
    Key(0x011B);
    EXPECT_FALSE(schemes_dialog(&u, &l));
    EXPECT_EQ(l.current, 1);
    EXPECT_EQ(u.theme.desktop.foreground, color.desktop.foreground);

    // End, then OK: Sunset, its desktop red on yellow.
    Key(0x4F00);
    Key(0x1C0D);
    EXPECT_TRUE(schemes_dialog(&u, &l));
    EXPECT_EQ(l.current, 7);
    EXPECT_EQ(u.theme.desktop.foreground, GFX_LIGHT_RED);
    EXPECT_EQ(u.theme.desktop.background, GFX_YELLOW);
}

void PaintNothing(ui *, gfx_rect, int) {}

TEST_F(Dialogs, PagedListBox)
{
    const char *names[]    = {"One", "Two", "Three"};
    ui_control  controls[] = {
        {UI_LIST, 8, 8, 200, 120, "Pages", 0, 0, 0, nullptr, names, 3, 0, PaintNothing},
        {UI_BUTTON, 0, 0, 0, 0, "&OK", 0, UI_DEFAULT, 0},
    };
    ui_dialog d = {"Test", 240, 140, controls, 2, nullptr};

    // One page at a time: Down twice, then down again stays on the last.
    Key(0x5000);
    Key(0x5000);
    Key(0x5000);
    Key(0x1C0D);
    EXPECT_EQ(ui_dialog_run(&u, &d), 1);
    EXPECT_EQ(controls[0].value, 2);
    EXPECT_EQ(controls[0].top, 2);

    Key(0x4800);
    Key(0x1C0D);
    EXPECT_EQ(ui_dialog_run(&u, &d), 1);
    EXPECT_EQ(controls[0].value, 1);
    EXPECT_EQ(controls[0].top, 1);
}

}  // namespace