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
 * @file tui_tests.cpp
 * @brief Unit tests for the text-mode user interface.
 */

#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>

#include <gtest/gtest.h>

#include <tui/tui.h>

namespace
{

/** A screen of 80x25 whose backend keeps nothing but plays back the events queued. */
struct Screen
{
    tui_screen            screen{};
    std::deque<tui_event> events;
    int                   presents = 0;
    std::string           watch;  ///< Text to look for each time the screen is shown.
    bool                  seen       = false;
    bool                  cursor_on  = false;
    unsigned              cursor_row = 0, cursor_column = 0;

    Screen()
    {
        tui_backend backend{};

        backend.present = [](void *context, const uint16_t *, unsigned, unsigned, unsigned)
        {
            auto *self = static_cast<Screen *>(context);

            self->presents++;

            if(!self->watch.empty() && self->find(self->watch.c_str()) >= 0) self->seen = true;
        };
        backend.next_event = [](void *context, tui_event *event, bool) -> bool
        {
            auto *self = static_cast<Screen *>(context);

            if(self->events.empty()) return false;

            *event = self->events.front();
            self->events.pop_front();
            return true;
        };
        backend.cursor = [](void *context, unsigned row, unsigned column, bool visible)
        {
            auto *self          = static_cast<Screen *>(context);
            self->cursor_on     = visible;
            self->cursor_row    = row;
            self->cursor_column = column;
        };
        backend.allocate = std::malloc;
        backend.free     = std::free;
        backend.context  = this;

        EXPECT_TRUE(tui_open(&screen, 80, 25, &backend, &tui_theme_dos));
    }

    ~Screen() { tui_close(&screen); }

    void key(uint16_t key, uint8_t modifiers = 0)
    {
        tui_event e{};

        e.kind      = TUI_EVENT_KEY;
        e.key       = key;
        e.modifiers = modifiers;
        events.push_back(e);
    }

    void type(const char *text)
    {
        for(; *text; text++) key((uint8_t)*text);
    }

    uint16_t cell(int row, int column) const { return screen.cells[row * 80 + column]; }

    char ch(int row, int column) const { return (char)(cell(row, column) & 0xFF); }

    uint8_t attribute(int row, int column) const { return (uint8_t)(cell(row, column) >> 8); }

    std::string text(int row, int column, int width) const
    {
        std::string s;

        for(int i = 0; i < width; i++) s += ch(row, column + i);

        return s;
    }

    /** Finds @p what on the screen: its row, or -1. */
    int find(const char *what) const
    {
        for(int r = 0; r < 25; r++)
            if(text(r, 0, 80).find(what) != std::string::npos) return r;

        return -1;
    }
};

}  // namespace

TEST(Tui, Labels)
{
    Screen s;

    EXPECT_EQ(tui_label_width("&File"), 4);
    EXPECT_EQ(tui_label_hotkey("&File"), 'F');
    EXPECT_EQ(tui_label_hotkey("Save &as"), 'A');
    EXPECT_EQ(tui_label_hotkey("Rock && roll"), 0);
    EXPECT_EQ(tui_label_width("Rock && roll"), 11);

    EXPECT_EQ(tui_label(&s.screen, 2, 3, "E&xit", 0x70, 0x7F), 4);
    EXPECT_EQ(s.text(2, 3, 4), "Exit");
    EXPECT_EQ(s.attribute(2, 3), 0x70);
    EXPECT_EQ(s.attribute(2, 4), 0x7F);
}

TEST(Tui, FrameShadowAndRestore)
{
    Screen   s;
    tui_rect r = {5, 10, 4, 20};

    tui_fill(&s.screen, {0, 0, 25, 80}, '.', 0x17);

    uint16_t *saved = tui_save(&s.screen, {5, 10, 5, 22});

    tui_frame(&s.screen, r, 0x70, false, "Title", 0x70);
    tui_shadow(&s.screen, r);

    EXPECT_EQ((uint8_t)s.ch(5, 10), 0xDA);
    EXPECT_EQ((uint8_t)s.ch(8, 29), 0xD9);
    EXPECT_NE(s.text(5, 10, 20).find(" Title "), std::string::npos);

    // The shadow keeps the characters under it and darkens them.
    EXPECT_EQ(s.ch(6, 30), '.');
    EXPECT_EQ(s.attribute(6, 30), 0x08);
    EXPECT_EQ(s.attribute(9, 12), 0x08);
    EXPECT_EQ(s.attribute(9, 11), 0x17);

    tui_restore(&s.screen, {5, 10, 5, 22}, saved);
    EXPECT_EQ(s.ch(5, 10), '.');
    EXPECT_EQ(s.attribute(6, 30), 0x17);

    tui_flush(&s.screen);
    EXPECT_GT(s.presents, 0);
}

TEST(Tui, MessageBox)
{
    Screen s;

    // Esc gives the last button, the one that cancels.
    s.key(27);
    EXPECT_EQ(tui_message(&s.screen, "Question", "Save the file?", "&Yes|&No|Cancel", false), 2);

    // A letter presses its button; Enter the default, the first.
    s.key('n');
    EXPECT_EQ(tui_message(&s.screen, "Question", "Save the file?", "&Yes|&No|Cancel", false), 1);
    s.key('\r');
    EXPECT_EQ(tui_message(&s.screen, "Question", "Save the file?", "&Yes|&No|Cancel", false), 0);

    // Tab and Enter press the button with the focus.
    s.key('\t');
    s.key('\r');
    EXPECT_EQ(tui_message(&s.screen, "Question", "Save the file?", "&Yes|&No|Cancel", false), 1);

    // What was under it comes back.
    EXPECT_EQ(s.find("Save the file?"), -1);
}

TEST(Tui, MessageTextKeepsAmpersands)
{
    Screen s;

    s.watch = "Tom & Jerry";
    s.key(27);
    EXPECT_EQ(tui_message(&s.screen, "Note", "Tom & Jerry", "OK", false), 0);
    EXPECT_TRUE(s.seen);
    EXPECT_EQ(s.find("Tom & Jerry"), -1);
}

TEST(Tui, DialogControls)
{
    Screen      s;
    char        name[16]   = "OLD";
    tui_control controls[] = {
        {.kind = TUI_LABEL, .row = 1, .column = 2, .label = "&Name:"},
        {.kind = TUI_FIELD, .row = 1, .column = 9, .width = 12, .text = name, .size = sizeof(name)},
        {.kind = TUI_CHECK, .row = 3, .column = 2, .label = "&Match case"},
        {.kind = TUI_RADIO, .row = 4, .column = 2, .label = "&Up", .checked = true, .group = 1},
        {.kind = TUI_RADIO, .row = 5, .column = 2, .label = "&Down", .group = 1},
        {.kind = TUI_BUTTON, .row = 7, .column = 2, .label = "OK", .id = 10, .is_default = true},
        {.kind = TUI_BUTTON, .row = 7, .column = 12, .label = "Cancel", .id = 11, .is_cancel = true},
    };
    tui_dialog d = {.title    = "Find",
                    .row      = -1,
                    .column   = -1,
                    .rows     = 10,
                    .columns  = 30,
                    .controls = controls,
                    .count    = 7,
                    .focus    = 1};

    // Typing into the field, Alt-M for the check box, D for the second radio button, then Enter for OK.
    s.key(8);
    s.key(8);
    s.key(8);
    s.type("new");
    s.key('M', TUI_MOD_ALT);
    s.key('d');
    s.key('\r');

    EXPECT_EQ(tui_dialog_run(&s.screen, &d), 10);
    EXPECT_STREQ(name, "new");
    EXPECT_TRUE(controls[2].checked);
    EXPECT_FALSE(controls[3].checked);
    EXPECT_TRUE(controls[4].checked);

    // Esc gives the cancel button.
    s.key(27);
    EXPECT_EQ(tui_dialog_run(&s.screen, &d), 11);

    // Alt-N, from a label, goes to the field after it; the arrows move the radio buttons.
    d.focus = 4;
    s.key(TUI_KEY_UP);
    s.key('N', TUI_MOD_ALT);
    s.type("x");
    s.key('\t');
    s.key(' ');
    s.key(27);
    EXPECT_EQ(tui_dialog_run(&s.screen, &d), 11);
    EXPECT_TRUE(controls[3].checked);
    EXPECT_STREQ(name, "newx");
    EXPECT_FALSE(controls[2].checked);
}

TEST(Tui, ListAndProgress)
{
    Screen            s;
    const char *const items[]    = {"one", "two", "three", "four", "five", "six"};
    tui_control       controls[] = {
        {.kind = TUI_LIST, .row = 1, .column = 1, .width = 14, .height = 5, .items = items, .count = 6},
        {.kind = TUI_PROGRESS, .row = 7, .column = 1, .width = 20, .value = 5, .maximum = 10},
        {.kind = TUI_BUTTON, .row = 8, .column = 1, .label = "OK", .id = 1, .is_default = true},
    };
    tui_dialog d = {
        .title = "List", .row = 2, .column = 2, .rows = 12, .columns = 30, .controls = controls, .count = 3};

    s.key(TUI_KEY_DOWN);
    s.key(TUI_KEY_END);
    s.key(TUI_KEY_UP);
    s.key('\r');

    EXPECT_EQ(tui_dialog_run(&s.screen, &d), 1);
    EXPECT_EQ(controls[0].selected, 4);
    EXPECT_EQ(controls[0].top, 3);

    // A modeless dialog stays until it is hidden; its bar is half done.
    uint16_t *saved = tui_dialog_show(&s.screen, &d);

    EXPECT_EQ((uint8_t)s.ch(2 + 1 + 7, 2 + 1 + 1 + 9), 0xDB);
    EXPECT_EQ((uint8_t)s.ch(2 + 1 + 7, 2 + 1 + 1 + 10), 0xB0);

    tui_dialog_hide(&s.screen, &d, saved);
    EXPECT_EQ(s.find("List"), -1);
}

namespace
{

const tui_menu_item file_items[] = {
    {     "&New", nullptr, 1,                  0},
    { "&Open...",    "F3", 2,                  0},
    {         "", nullptr, 0, TUI_ITEM_SEPARATOR},
    {"&Print...", nullptr, 3,  TUI_ITEM_DISABLED},
    {    "E&xit", nullptr, 4,                  0},
};
const tui_menu_item edit_items[] = {
    { "Cu&t", "Shift+Del", 5,                0},
    {"&Copy",  "Ctrl+Ins", 6, TUI_ITEM_CHECKED},
};
tui_menu menus[] = {
    {"&File", file_items, 5},
    {"&Edit", edit_items, 2}
};

}  // namespace

TEST(Tui, Menus)
{
    Screen       s;
    tui_menu_bar bar = {menus, 2, 0};
    tui_event    alt{};

    alt.kind = TUI_EVENT_KEY;
    alt.key  = TUI_KEY_ALT;

    tui_menu_bar_draw(&s.screen, &bar, -1, false);
    EXPECT_NE(s.text(0, 0, 20).find("File"), std::string::npos);
    EXPECT_TRUE(tui_menu_opens(&bar, &alt));

    // Alt, then the arrows: Down opens File, Up wraps past Exit's separator to Exit.
    s.key(TUI_KEY_DOWN);
    s.key(TUI_KEY_UP);
    s.key('\r');
    EXPECT_EQ(tui_menu_run(&s.screen, &bar, &alt), 4);

    // Alt-E opens Edit at once; T chooses Cut.
    tui_event alt_e = alt;

    alt_e.key       = 'E';
    alt_e.modifiers = TUI_MOD_ALT;
    EXPECT_TRUE(tui_menu_opens(&bar, &alt_e));
    s.key('t');
    EXPECT_EQ(tui_menu_run(&s.screen, &bar, &alt_e), 5);

    // A disabled item cannot be chosen; Esc leaves with nothing.
    s.key('f');
    s.key('p');
    s.key(27);
    EXPECT_EQ(tui_menu_run(&s.screen, &bar, &alt), 0);

    // Right moves to Edit; its box shows the shortcut, and goes when the menus close.
    s.key('\r');
    s.key(TUI_KEY_RIGHT);
    s.key(TUI_KEY_DOWN);
    s.key('\r');
    EXPECT_EQ(tui_menu_run(&s.screen, &bar, &alt), 6);
    EXPECT_EQ(s.find("Ctrl+Ins"), -1);
}