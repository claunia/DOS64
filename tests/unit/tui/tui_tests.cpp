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
#include <vector>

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
    bool                  seen         = false;
    bool                  cursor_on    = false;
    tui_cursor_shape      cursor_shape = TUI_CURSOR_HIDDEN;
    unsigned              cursor_row = 0, cursor_column = 0;

    /** @p lead_bytes: the ranges of a double-byte code page's lead bytes, as the backend gives them, or none. */
    explicit Screen(const uint8_t *lead_bytes = nullptr)
    {
        tui_backend backend{};

        backend.lead_bytes = lead_bytes;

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
        backend.cursor = [](void *context, unsigned row, unsigned column, tui_cursor_shape shape)
        {
            auto *self          = static_cast<Screen *>(context);
            self->cursor_on     = shape != TUI_CURSOR_HIDDEN;
            self->cursor_shape  = shape;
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

    /** A mouse event at @p row, @p column: @p pressed and @p released change the buttons held. */
    void mouse(int row, int column, uint8_t pressed, uint8_t released, int wheel = 0, bool double_click = false)
    {
        tui_event e{};

        buttons        = (uint8_t)((buttons | pressed) & ~released);
        e.kind         = TUI_EVENT_MOUSE;
        e.row          = (uint16_t)row;
        e.column       = (uint16_t)column;
        e.buttons      = buttons;
        e.pressed      = pressed;
        e.released     = released;
        e.wheel        = (int8_t)wheel;
        e.double_click = double_click;
        events.push_back(e);
    }

    /** A click: the left button pressed and let go. */
    void click(int row, int column)
    {
        mouse(row, column, TUI_MOUSE_LEFT, 0);
        mouse(row, column, 0, TUI_MOUSE_LEFT);
    }

    uint8_t buttons = 0;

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

    // Alt-N, from a label, goes to the field after it and selects its text, which x replaces; the arrows move the
    // radio buttons.
    d.focus = 4;
    s.key(TUI_KEY_UP);
    s.key('N', TUI_MOD_ALT);
    s.type("x");
    s.key('\t');
    s.key(' ');
    s.key(27);
    EXPECT_EQ(tui_dialog_run(&s.screen, &d), 11);
    EXPECT_TRUE(controls[3].checked);
    EXPECT_STREQ(name, "x");
    EXPECT_FALSE(controls[2].checked);
}

TEST(Tui, ListAndProgress)
{
    Screen            s;
    const char *const items[]    = {"one", "two", "three", "four", "five", "$six"};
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

    // A letter goes to the next item that starts with it, round to the first.
    s.key(TUI_KEY_HOME);
    s.key('t');
    s.key('T');
    s.key('t');
    s.key('\r');
    EXPECT_EQ(tui_dialog_run(&s.screen, &d), 1);
    EXPECT_EQ(controls[0].selected, 1);  // two, three, then two again.

    // Symbols before the first letter are passed over, as $six's $.
    s.key('s');
    s.key('\r');
    EXPECT_EQ(tui_dialog_run(&s.screen, &d), 1);
    EXPECT_EQ(controls[0].selected, 5);

    // A list of check boxes: Space checks the item selected, or clears it.
    bool checks[3]     = {false, true, false};
    controls[0].checks = checks;
    s.key(TUI_KEY_HOME);
    s.key(' ');
    s.key(TUI_KEY_DOWN);
    s.key(' ');
    s.key('\r');
    EXPECT_EQ(tui_dialog_run(&s.screen, &d), 1);
    EXPECT_TRUE(checks[0]);
    EXPECT_FALSE(checks[1]);
    EXPECT_FALSE(checks[2]);
    controls[0].checks = nullptr;

    // A key of the dialog's own ends it, before the list takes it.
    const tui_dialog_key keys[] = {
        {TUI_KEY_END, 7}
    };

    d.keys      = keys;
    d.key_count = 1;
    s.key(TUI_KEY_HOME);
    s.key(TUI_KEY_END);
    EXPECT_EQ(tui_dialog_run(&s.screen, &d), 7);
    EXPECT_EQ(controls[0].selected, 0);
    d.keys      = NULL;
    d.key_count = 0;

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

TEST(Tui, MenusWithTheMouse)
{
    Screen       s;
    tui_menu_bar bar = {menus, 2, 0};
    tui_event    press{};

    press.kind    = TUI_EVENT_MOUSE;
    press.row     = 0;
    press.column  = 2;
    press.buttons = press.pressed = TUI_MOUSE_LEFT;
    tui_menu_bar_draw(&s.screen, &bar, -1, false);
    EXPECT_TRUE(tui_menu_opens(&bar, &press));

    // Only a press on a title opens the menus.
    tui_event elsewhere = press;

    elsewhere.column = 40;
    EXPECT_FALSE(tui_menu_opens(&bar, &elsewhere));

    // Pressed on File, dragged down to Open... and let go there.
    s.buttons = TUI_MOUSE_LEFT;
    s.mouse(3, 4, 0, 0);
    s.mouse(3, 4, 0, TUI_MOUSE_LEFT);
    EXPECT_EQ(tui_menu_run(&s.screen, &bar, &press), 2);

    // A click on File leaves it open; a click on Exit chooses it.
    s.buttons = TUI_MOUSE_LEFT;
    s.mouse(0, 2, 0, TUI_MOUSE_LEFT);
    s.click(6, 4);
    EXPECT_EQ(tui_menu_run(&s.screen, &bar, &press), 4);

    // A click on the disabled Print... does nothing, nor on the separator; a press elsewhere leaves.
    s.buttons = TUI_MOUSE_LEFT;
    s.mouse(0, 2, 0, TUI_MOUSE_LEFT);
    s.click(5, 4);
    s.click(4, 4);
    s.mouse(20, 40, TUI_MOUSE_LEFT, 0);
    EXPECT_EQ(tui_menu_run(&s.screen, &bar, &press), 0);
    EXPECT_EQ(s.find("Open..."), -1);

    // Dragging along the bar opens Edit, and its first item is chosen.
    s.events.clear();
    s.buttons = TUI_MOUSE_LEFT;
    s.mouse(0, 8, 0, 0);
    s.mouse(2, 9, 0, 0);
    s.mouse(2, 9, 0, TUI_MOUSE_LEFT);
    EXPECT_EQ(tui_menu_run(&s.screen, &bar, &press), 5);
}

TEST(Tui, FieldsTheKeyboardReachesAreSelected)
{
    Screen      s;
    char        first[16] = "40", second[16] = "COM2";
    tui_control controls[] = {
        {.kind       = TUI_FIELD,
         .row        = 1,
         .column     = 2,
         .width      = 12,
         .text       = first,
         .size       = sizeof(first),
         .select_all = true},
        {.kind = TUI_FIELD, .row = 3, .column = 2, .width = 12, .text = second, .size = sizeof(second)},
        {.kind = TUI_BUTTON, .row = 7, .column = 2, .label = "OK", .id = 10, .is_default = true},
    };
    tui_dialog d = {.title    = "Values",
                    .row      = -1,
                    .column   = -1,
                    .rows     = 10,
                    .columns  = 30,
                    .controls = controls,
                    .count    = 3,
                    .focus    = 0};

    // The first focus selects as its owner says: 200 replaces 40; Tab selects COM2, which Backspace clears.
    s.type("200");
    s.key('\t');
    s.key(8);
    s.type("COM3");
    s.key('\r');
    EXPECT_EQ(tui_dialog_run(&s.screen, &d), 10);
    EXPECT_STREQ(first, "200");
    EXPECT_STREQ(second, "COM3");

    // Drawn selected: its text in the field's colours swapped, while it has the focus.
    controls[0].select_all = true;
    d.focus                = 0;
    tui_dialog_draw(&s.screen, &d);
    const uint8_t focused = s.screen.theme->field_focused;
    EXPECT_EQ(s.attribute(9, 28), (uint8_t)((focused & 0x07) << 4 | (focused >> 4 & 0x07)));
    EXPECT_EQ(s.attribute(9, 31), focused);

    // A click gives the focus without selecting, and puts the cursor where it was, or after the text past it.
    controls[0].select_all = false;
    s.click(11, 35);
    s.type("0");
    s.click(11, 28);
    s.type("1");
    s.key('\r');
    EXPECT_EQ(tui_dialog_run(&s.screen, &d), 10);
    EXPECT_STREQ(second, "1COM30");
}

TEST(Tui, DialogWithTheMouse)
{
    Screen      s;
    char        name[16]   = "";
    tui_control controls[] = {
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
                    .count    = 6,
                    .focus    = 0};

    // The frame is at row 7, column 25: a control at row r and column c is at 8 + r and 26 + c.
    s.click(11, 30);  // Match case.
    s.click(13, 28);  // Down.
    s.mouse(15, 29, TUI_MOUSE_LEFT, 0);
    s.mouse(15, 50, 0, TUI_MOUSE_LEFT);  // OK pressed, let go elsewhere: not pressed.
    s.click(5, 5);                       // Outside the dialog.
    s.click(15, 40);                     // Cancel.
    EXPECT_EQ(tui_dialog_run(&s.screen, &d), 11);
    EXPECT_TRUE(controls[1].checked);
    EXPECT_TRUE(controls[3].checked);
    EXPECT_FALSE(controls[2].checked);
    EXPECT_EQ(d.focus, 5);

    // A click on the field gives it the focus, for typing.
    s.click(9, 36);
    s.type("abc");
    s.click(15, 29);
    EXPECT_EQ(tui_dialog_run(&s.screen, &d), 10);
    EXPECT_STREQ(name, "abc");
}

TEST(Tui, ListWithTheMouse)
{
    Screen            s;
    const char *const items[]    = {"one", "two", "three", "four", "five", "six"};
    tui_control       controls[] = {
        {.kind = TUI_LIST, .row = 1, .column = 1, .width = 14, .height = 6, .items = items, .count = 6},
        {.kind = TUI_BUTTON, .row = 8, .column = 1, .label = "OK", .id = 1, .is_default = true},
        {.kind = TUI_BUTTON, .row = 8, .column = 10, .label = "Cancel", .id = 2, .is_cancel = true},
    };
    tui_dialog d = {
        .title = "List", .row = 2, .column = 2, .rows = 12, .columns = 30, .controls = controls, .count = 3};

    // The box is at row 4, column 4: items on rows 5 to 8, the scroll bar in column 17.
    uint16_t *saved = tui_dialog_show(&s.screen, &d);

    EXPECT_EQ((uint8_t)s.ch(5, 17), 0x18);
    EXPECT_EQ((uint8_t)s.ch(6, 17), 0xDB);
    EXPECT_EQ((uint8_t)s.ch(7, 17), 0xB0);
    EXPECT_EQ((uint8_t)s.ch(8, 17), 0x19);
    tui_dialog_hide(&s.screen, &d, saved);

    // The wheel scrolls, the selection staying; the arrows scroll a line.
    s.mouse(6, 8, 0, 0, 2);
    s.click(5, 17);
    s.click(6, 8);
    s.key(27);
    EXPECT_EQ(tui_dialog_run(&s.screen, &d), 2);
    EXPECT_EQ(controls[0].top, 1);
    EXPECT_EQ(controls[0].selected, 2);

    // A double click on an item chooses it with the default button.
    s.click(7, 8);
    s.mouse(7, 8, TUI_MOUSE_LEFT, 0, 0, true);
    s.mouse(7, 8, 0, TUI_MOUSE_LEFT);
    EXPECT_EQ(tui_dialog_run(&s.screen, &d), 1);
    EXPECT_EQ(controls[0].selected, 3);

    // The thumb dragged to the bottom of the track shows the last items.
    controls[0].top = 0;
    s.mouse(6, 17, TUI_MOUSE_LEFT, 0);
    s.mouse(7, 17, 0, 0);
    s.mouse(7, 17, 0, TUI_MOUSE_LEFT);
    s.key(27);
    EXPECT_EQ(tui_dialog_run(&s.screen, &d), 2);
    EXPECT_EQ(controls[0].top, 2);
}

TEST(Tui, DoubleByteTextAndFields)
{
    static const uint8_t cp932[] = {0x81, 0x9F, 0xE0, 0xFC, 0, 0};
    Screen               s(cp932);

    EXPECT_TRUE(tui_lead_byte(&s.screen, 0x93));
    EXPECT_FALSE(tui_lead_byte(&s.screen, 0xB1));
    Screen single;

    EXPECT_FALSE(tui_lead_byte(&single.screen, 0x93));

    // A pair that does not fit whole leaves a blank.
    EXPECT_EQ(tui_text(&s.screen, 0, 0, 3, "A\x93\xFA\x96\x7B", 0x07, false), 3);
    EXPECT_EQ(s.text(0, 0, 3), "A\x93\xFA");
    EXPECT_EQ(tui_text(&s.screen, 1, 0, 4, "A\x93\xFA\x96\x7B", 0x07, false), 4);
    EXPECT_EQ(s.text(1, 0, 4), "A\x93\xFA ");

    // Overwriting half of a character blanks its other half; rewriting the same byte, as a shadow does, does not.
    tui_text(&s.screen, 2, 0, 10, "\x93\xFA\x96\x7B\x8C\xEA", 0x07, false);
    tui_put(&s.screen, 2, 1, '|', 0x70);
    tui_put(&s.screen, 2, 4, 0x8C, 0x08);
    EXPECT_EQ(s.text(2, 0, 6), " |\x96\x7B\x8C\xEA");
    tui_put_pair(&s.screen, 2, 3, 0x82, 0xA0, 0x07);
    EXPECT_EQ(s.text(2, 0, 6), " | \x82\xA0 ");
    tui_put(&s.screen, 2, 4, 'x', 0x07);
    EXPECT_EQ(s.text(2, 0, 6), " |  x ");
    tui_put_pair(&s.screen, 2, 79, 0x82, 0xA0, 0x07);
    EXPECT_EQ(s.ch(2, 79), ' ');

    // Labels write pairs whole, as do message boxes' lines.
    EXPECT_EQ(tui_label(&s.screen, 4, 0, "&1 \x93\xFA\x96\x7B.TXT", 0x70, 0x7F), 10);
    EXPECT_EQ(s.text(4, 0, 10), "1 \x93\xFA\x96\x7B.TXT");
    EXPECT_EQ(s.attribute(4, 0), 0x7F);
    EXPECT_EQ(s.attribute(4, 3), 0x70);

    // A window over characters cut by its edges blanks their other halves, and putting back what was under it brings
    // them back whole.
    tui_text(&s.screen, 3, 0, 10, "\x93\xFA\x96\x7B\x8C\xEA\x82\xA0", 0x07, false);

    tui_rect  area  = {3, 3, 1, 4};
    uint16_t *saved = tui_save(&s.screen, area);

    tui_fill(&s.screen, area, '#', 0x70);
    EXPECT_EQ(s.text(3, 0, 8), "\x93\xFA #### ");
    tui_restore(&s.screen, area, saved);
    EXPECT_EQ(s.text(3, 0, 8), "\x93\xFA\x96\x7B\x8C\xEA\x82\xA0");

    // Backspace takes a pair whole; a lead byte waits for its trail byte, and goes when what follows cannot be one.
    char        name[8]    = "a\x93\xFA";
    tui_control controls[] = {
        { .kind = TUI_FIELD, .row = 1, .column = 2,    .width = 4, .text = name, .size = sizeof(name)},
        {.kind = TUI_BUTTON, .row = 3, .column = 2, .label = "OK",     .id = 10,   .is_default = true},
    };
    tui_dialog d = {.title = "Name", .row = 0, .column = 0, .rows = 6, .columns = 20, .controls = controls, .count = 2};

    s.key(8);
    s.key(0x96);
    s.key(0x7B);
    s.key(0x82);
    s.key(' ');
    s.key('\r');
    EXPECT_EQ(tui_dialog_run(&s.screen, &d), 10);
    EXPECT_STREQ(name, "a\x96\x7B ");

    // The field shows whole pairs from the left: "a日本" in four cells skips the "a" and a pair cut in two.
    strcpy(name, "a\x93\xFA\x96\x7B");
    s.key(27);
    tui_dialog_run(&s.screen, &d);
    tui_dialog_draw(&s.screen, &d);
    EXPECT_EQ(s.text(2, 3, 4), std::string("\x96\x7B  "));

    // A lead byte without room for its trail byte is not typed.
    strcpy(name, "abcdef");
    s.key(0x93);
    s.key('\r');
    tui_dialog_run(&s.screen, &d);
    EXPECT_STREQ(name, "abcdef");

    // A canvas is drawn by its owner each time, as a preview of the field's text.
    tui_control canvas = {.kind = TUI_CANVAS, .row = 2, .column = 2, .width = 4, .height = 1};
    canvas.paint       = [](tui_screen *screen, int row, int column, int width, int, void *context)
    { tui_text(screen, row, column, width, static_cast<const char *>(context), 0x1F, true); };
    canvas.context            = name;
    tui_control with_canvas[] = {controls[0], controls[1], canvas};
    tui_dialog  e             = d;
    e.controls                = with_canvas;
    e.count                   = 3;
    strcpy(name, "xy");
    tui_dialog_draw(&s.screen, &e);
    EXPECT_EQ(s.text(3, 3, 4), std::string("xy  "));
    EXPECT_EQ(s.attribute(3, 3), 0x1F);

    // A secret field shows a star for each character, its text kept as typed.
    strcpy(name, "ab");
    controls[0].secret = true;
    tui_dialog_draw(&s.screen, &d);
    EXPECT_EQ(s.text(2, 3, 4), std::string("**  "));
    EXPECT_STREQ(name, "ab");
}

// ----- Views

namespace
{

tui_event key_event(uint16_t key, uint8_t modifiers = 0)
{
    tui_event e{};

    e.kind      = TUI_EVENT_KEY;
    e.key       = key;
    e.modifiers = modifiers;
    return e;
}

tui_event mouse_event(int row, int column, uint8_t pressed, int wheel = 0, bool double_click = false)
{
    tui_event e{};

    e.kind         = TUI_EVENT_MOUSE;
    e.row          = (uint16_t)row;
    e.column       = (uint16_t)column;
    e.buttons      = pressed;
    e.pressed      = pressed;
    e.wheel        = (int8_t)wheel;
    e.double_click = double_click;
    return e;
}

const char *const tab_labels[] = {"&System", "&CPU", "&Memory"};

/** A table of 30 rows of "Name n" and "n * 100", right-aligned. */
const tui_column table_columns[] = {
    { "Name", 0, false},
    {"Value", 8,  true}
};

const char *table_cell(void *, unsigned row, unsigned column)
{
    static std::string text;

    text = column == 0 ? "Name " + std::to_string(row) : std::to_string(row * 100);
    return text.c_str();
}

tui_table make_table(int selected)
{
    tui_table t{};

    t.columns      = table_columns;
    t.column_count = 2;
    t.rows         = 30;
    t.cell         = table_cell;
    t.headings     = true;
    t.selected     = selected;
    return t;
}

}  // namespace

TEST(TuiViews, Tabs)
{
    Screen   s;
    tui_tabs tabs{tab_labels, 3, 0};

    tui_tabs_draw(&s.screen, 1, 0, 80, &tabs, true);
    EXPECT_EQ(s.text(1, 1, 6), "System");
    EXPECT_EQ(s.attribute(1, 1), tui_theme_dos.tab_selected);
    EXPECT_EQ(s.text(1, 9, 3), "CPU");

    tui_event right = key_event(TUI_KEY_RIGHT);

    EXPECT_FALSE(tui_tabs_event(&tabs, 1, 0, 80, &right, false)) << "arrows need the focus";
    EXPECT_TRUE(tui_tabs_event(&tabs, 1, 0, 80, &right, true));
    EXPECT_EQ(tabs.selected, 1);

    tui_event ctrl = key_event(TUI_KEY_PAGE_DOWN, TUI_MOD_CTRL);

    EXPECT_TRUE(tui_tabs_event(&tabs, 1, 0, 80, &ctrl, false));
    EXPECT_EQ(tabs.selected, 2);
    EXPECT_TRUE(tui_tabs_event(&tabs, 1, 0, 80, &ctrl, false));
    EXPECT_EQ(tabs.selected, 0) << "it wraps";

    tui_event alt = key_event('M', TUI_MOD_ALT);

    EXPECT_TRUE(tui_tabs_event(&tabs, 1, 0, 80, &alt, false));
    EXPECT_EQ(tabs.selected, 2);

    tui_event click = mouse_event(1, 10, TUI_MOUSE_LEFT);

    EXPECT_TRUE(tui_tabs_event(&tabs, 1, 0, 80, &click, false));
    EXPECT_EQ(tabs.selected, 1);
}

TEST(TuiViews, Table)
{
    Screen    s;
    tui_table t    = make_table(0);
    tui_rect  rect = {2, 0, 11, 40};

    tui_table_draw(&s.screen, rect, &t, true);
    EXPECT_EQ(s.text(2, 0, 4), "Name");
    EXPECT_EQ(s.attribute(2, 0), tui_theme_dos.heading);
    EXPECT_EQ(s.text(2, 31, 8), "   Value") << "right-aligned in its column, before the scroll bar";
    EXPECT_EQ(s.text(3, 0, 6), "Name 0");
    EXPECT_EQ(s.attribute(3, 0), tui_theme_dos.list_selected);
    EXPECT_EQ(s.text(4, 36, 3), "100");
    EXPECT_EQ((uint8_t)s.ch(3, 39), 0x18) << "a scroll bar: 30 rows in 10 lines";

    // The selection moves and the table follows it.
    tui_event end = key_event(TUI_KEY_END);

    ASSERT_TRUE(tui_table_event(&t, rect, &end, true));
    EXPECT_EQ(t.selected, 29);
    EXPECT_EQ(t.top, 20);

    tui_event up = key_event(TUI_KEY_PAGE_UP);

    tui_table_event(&t, rect, &up, true);
    EXPECT_EQ(t.selected, 19);

    // A click selects the row under the pointer; the wheel scrolls.
    tui_event click = mouse_event(5, 3, TUI_MOUSE_LEFT);

    tui_table_event(&t, rect, &click, false);
    EXPECT_EQ(t.selected, t.top + 2);

    tui_event wheel = mouse_event(5, 3, 0, -1);

    t.top = 9;
    tui_table_event(&t, rect, &wheel, false);
    EXPECT_EQ(t.top, 6);
}

TEST(TuiViews, TableWithoutSelection)
{
    Screen    s;
    tui_table t    = make_table(-1);
    tui_rect  rect = {0, 0, 11, 40};
    tui_event down = key_event(TUI_KEY_DOWN), end = key_event(TUI_KEY_END);

    tui_table_event(&t, rect, &down, true);
    EXPECT_EQ(t.top, 1) << "the arrows scroll";
    tui_table_event(&t, rect, &end, true);
    EXPECT_EQ(t.top, 20) << "to the last page";

    tui_table_draw(&s.screen, rect, &t, true);
    EXPECT_EQ(s.attribute(1, 0), tui_theme_dos.list) << "no row is selected";
}

TEST(TuiViews, Tree)
{
    Screen        s;
    tui_tree_node nodes[] = {
        { "PCI", 0,  true},
        {"Host", 1, false},
        {"Disk", 2, false},
        { "VGA", 1, false},
        { "USB", 0, false},
        { "Hub", 1, false},
    };
    tui_tree t{nodes, 6, 0, 0};
    tui_rect rect = {0, 0, 10, 40};

    tui_tree_draw(&s.screen, rect, &t, true);
    EXPECT_EQ(s.ch(0, 0), '-') << "PCI is open";
    EXPECT_EQ(s.text(0, 1, 3), "PCI");
    EXPECT_EQ((uint8_t)s.ch(1, 0), 0xC3) << "Host has a sibling after it";
    EXPECT_EQ(s.ch(1, 2), '+');
    EXPECT_EQ(s.text(1, 3, 4), "Host");
    EXPECT_EQ((uint8_t)s.ch(2, 0), 0xC0) << "Disk is hidden, VGA is PCI's last child";
    EXPECT_EQ(s.text(2, 3, 3), "VGA");
    EXPECT_EQ(s.text(3, 1, 3), "USB");

    // Down to Host, Right opens it, Right again goes to Disk, Left goes back to Host.
    tui_event down = key_event(TUI_KEY_DOWN), right = key_event(TUI_KEY_RIGHT), left = key_event(TUI_KEY_LEFT);

    tui_tree_event(&t, rect, &down, true);
    EXPECT_EQ(t.selected, 1);
    tui_tree_event(&t, rect, &right, true);
    EXPECT_TRUE(nodes[1].open);
    tui_tree_event(&t, rect, &right, true);
    EXPECT_EQ(t.selected, 2);
    tui_tree_event(&t, rect, &left, true);
    EXPECT_EQ(t.selected, 1);

    // A click on USB's + opens it.
    tui_event click = mouse_event(4, 0, TUI_MOUSE_LEFT);

    tui_tree_draw(&s.screen, rect, &t, true);
    EXPECT_EQ(s.text(4, 1, 3), "USB");
    tui_tree_event(&t, rect, &click, false);
    EXPECT_EQ(t.selected, 4);
    EXPECT_TRUE(nodes[4].open);
}

TEST(TuiViews, GaugeAndGraph)
{
    Screen s;

    tui_gauge(&s.screen, 0, 0, 20, 50, 100, "50%", 0x70, 0x17);
    EXPECT_EQ((uint8_t)s.ch(0, 0), 0xDB);
    EXPECT_EQ((uint8_t)s.ch(0, 19), 0xB0);
    EXPECT_EQ(s.text(0, 8, 3), "50%");

    uint32_t values[] = {0, 1, 2, 3, 4};

    tui_graph(&s.screen, tui_rect{5, 0, 2, 5}, values, 5, 4, 0x0E);
    EXPECT_EQ(s.ch(6, 0), ' ');
    EXPECT_EQ((uint8_t)s.ch(6, 1), 0xDC) << "a half cell";
    EXPECT_EQ((uint8_t)s.ch(6, 2), 0xDB);
    EXPECT_EQ(s.ch(5, 2), ' ');
    EXPECT_EQ((uint8_t)s.ch(5, 3), 0xDC);
    EXPECT_EQ((uint8_t)s.ch(5, 4), 0xDB);
}

// ----- What the guide's first readers found

TEST(TuiFixes, EveryMarkedKeyOfALabel)
{
    Screen s;

    // Each character after an '&' is marked, and the label takes the cells tui_label_width() counts.
    EXPECT_EQ(tui_label(&s.screen, 24, 1, "&F1=Help  &Esc=Exit  A&&B", 0x30, 0x3F),
              tui_label_width("&F1=Help  &Esc=Exit  A&&B"));
    EXPECT_EQ(s.text(24, 1, 22), "F1=Help  Esc=Exit  A&B");
    EXPECT_EQ(s.attribute(24, 1), 0x3F);
    EXPECT_EQ(s.attribute(24, 2), 0x30);
    EXPECT_EQ(s.attribute(24, 10), 0x3F);
    EXPECT_EQ(s.attribute(24, 21), 0x30) << "&& is an ampersand, not marked";
    EXPECT_EQ(tui_label_hotkey("&F1=Help  &Esc=Exit"), 'F') << "the first is the hotkey";

    tui_status(&s.screen, "&F1=Help  &Esc=Exit");
    EXPECT_EQ(s.attribute(24, 10), tui_theme_dos.status_hotkey);
}

TEST(TuiFixes, AScreenWithoutMemoryShowsNothing)
{
    static int  presents;
    tui_backend backend{};
    tui_screen  screen;

    presents         = 0;
    backend.allocate = [](size_t) -> void * { return nullptr; };
    backend.free     = std::free;
    backend.present  = [](void *, const uint16_t *, unsigned, unsigned, unsigned) { presents++; };

    EXPECT_FALSE(tui_open(&screen, 80, 25, &backend, nullptr));
    tui_flush(&screen);
    EXPECT_EQ(presents, 0);
}

TEST(TuiFixes, ALeadByteAndALowByteAreTwoCharacters)
{
    static const uint8_t cp932[] = {0x81, 0x9F, 0xE0, 0xFC, 0, 0};
    Screen               s(cp932);

    // Below 0x40 no byte is a trail byte, for text as for the screen: the lead byte is written alone.
    EXPECT_EQ(tui_text(&s.screen, 0, 0, 2,
                       "A\x93"
                       "1",
                       0x07, false),
              2);
    EXPECT_EQ(s.text(0, 0, 2), "A\x93");
}

TEST(TuiFixes, APageOfATableWithoutSelection)
{
    tui_table t    = make_table(-1);
    tui_rect  rect = {0, 0, 11, 40};
    tui_event down = key_event(TUI_KEY_PAGE_DOWN), up = key_event(TUI_KEY_PAGE_UP);

    tui_table_event(&t, rect, &down, true);
    EXPECT_EQ(t.top, 10) << "one page of ten lines";
    tui_table_event(&t, rect, &up, true);
    EXPECT_EQ(t.top, 0);
}

TEST(TuiFixes, ATableShowsItsSelection)
{
    Screen    s;
    tui_table t    = make_table(25);
    tui_rect  rect = {0, 0, 11, 40};

    // A row the program selects is brought into sight.
    tui_table_draw(&s.screen, rect, &t, true);
    EXPECT_EQ(t.top, 16);
    EXPECT_EQ(s.text(10, 0, 7), "Name 25");

    // The wheel scrolls away from it, and the table stays where the wheel left it.
    tui_event wheel = mouse_event(5, 3, 0, -2);

    tui_table_event(&t, rect, &wheel, false);
    tui_table_draw(&s.screen, rect, &t, true);
    EXPECT_EQ(t.top, 10);

    // Fewer rows: the selection and the table come back to them.
    t.rows = 5;
    tui_table_draw(&s.screen, rect, &t, true);
    EXPECT_EQ(t.selected, 4);
    EXPECT_EQ(t.top, 0);
    EXPECT_EQ(s.text(5, 0, 6), "Name 4");
}

TEST(TuiFixes, OnlyTheTabsDrawnAreClicked)
{
    Screen   s;
    tui_tabs tabs{tab_labels, 3, 0};

    // In 16 cells "System" and "CPU" fit, "Memory" does not and is not drawn.
    tui_tabs_draw(&s.screen, 1, 0, 16, &tabs, false);
    EXPECT_EQ(s.text(1, 13, 3), "   ");

    tui_event click = mouse_event(1, 15, TUI_MOUSE_LEFT);

    EXPECT_FALSE(tui_tabs_event(&tabs, 1, 0, 16, &click, false));
    EXPECT_EQ(tabs.selected, 0);
}

TEST(TuiFixes, AGaugeKeepsPairsWhole)
{
    static const uint8_t cp932[] = {0x81, 0x9F, 0xE0, 0xFC, 0, 0};
    Screen               s(cp932);

    tui_gauge(&s.screen, 0, 0, 10, 0, 100, "\x93\xFA\x96\x7B", 0x70, 0x17);
    EXPECT_EQ(s.text(0, 3, 4), "\x93\xFA\x96\x7B");

    // A pair the bar's edge cuts is not written.
    tui_gauge(&s.screen, 1, 0, 3, 0, 100, "\x93\xFA\x96\x7B", 0x70, 0x17);
    EXPECT_EQ(s.text(1, 0, 2), "\x93\xFA");
    EXPECT_EQ((uint8_t)s.ch(1, 2), 0xB0);
}

TEST(TuiFixes, ATreeOfManyNodes)
{
    Screen                     s;
    std::vector<tui_tree_node> nodes(5000);

    for(size_t i = 0; i < nodes.size(); i++) nodes[i] = {"Node", (uint8_t)(i ? 1 : 0), true};

    tui_tree  t{nodes.data(), (unsigned)nodes.size(), 0, 0};
    tui_rect  rect = {0, 0, 10, 40};
    tui_event end  = key_event(TUI_KEY_END);

    tui_tree_event(&t, rect, &end, true);
    EXPECT_EQ(t.selected, 4999);
    EXPECT_EQ(t.top, 4990);
    tui_tree_draw(&s.screen, rect, &t, true);
    EXPECT_EQ(s.attribute(9, 3), tui_theme_dos.list_selected);
}

TEST(TuiFixes, AMenuReleasedAwayFromItsPress)
{
    Screen       s;
    tui_menu_bar bar = {menus, 2, 0};
    tui_event    alt = key_event(TUI_KEY_ALT);

    // Opened by a press on a status bar's "Alt=Menus": its release there leaves the menus open.
    s.buttons = TUI_MOUSE_LEFT;
    s.mouse(24, 3, 0, TUI_MOUSE_LEFT);
    s.key(TUI_KEY_DOWN);
    s.key('\r');
    EXPECT_EQ(tui_menu_run(&s.screen, &bar, &alt), 1);
}

TEST(TuiFixes, MenusWithNothingToChoose)
{
    static const tui_menu_item lines[] = {
        {"", nullptr, 9, TUI_ITEM_SEPARATOR},
    };
    tui_menu empty[] = {
        {"&Empty", nullptr, 0},
        {"&Lines",   lines, 1},
    };
    Screen       s;
    tui_menu_bar bar = {empty, 2, 0};
    tui_event    alt = key_event(TUI_KEY_ALT);

    s.key('\r');
    s.key(TUI_KEY_DOWN);
    s.key(TUI_KEY_END);
    s.key('\r');
    s.key(TUI_KEY_RIGHT);
    s.key(TUI_KEY_UP);
    s.key('\r');
    s.key(27);
    EXPECT_EQ(tui_menu_run(&s.screen, &bar, &alt), 0);
}

TEST(TuiFixes, F10WithAModifierIsTheProgramsKey)
{
    Screen       s;
    tui_menu_bar bar = {menus, 2, 0};
    tui_event    f10 = key_event(TUI_KEY_F1 + 9), shift_f10 = key_event(TUI_KEY_F1 + 9, TUI_MOD_SHIFT);

    EXPECT_TRUE(tui_menu_opens(&bar, &f10));
    EXPECT_FALSE(tui_menu_opens(&bar, &shift_f10));

    // In the menus, Shift+F10 does not leave them.
    s.key(TUI_KEY_F1 + 9, TUI_MOD_SHIFT);
    s.key(TUI_KEY_DOWN);
    s.key('\r');
    EXPECT_EQ(tui_menu_run(&s.screen, &bar, &f10), 1);
}

namespace
{

/** A dialog of a field and two buttons. */
struct Buttons
{
    char        text[16] = "";
    tui_control controls[3]{};
    tui_dialog  d{};

    Buttons(int first_id, int second_id)
    {
        controls[0].kind   = TUI_FIELD;
        controls[0].row    = 1;
        controls[0].column = 2;
        controls[0].width  = 10;
        controls[0].text   = text;
        controls[0].size   = sizeof(text);
        controls[1].kind   = TUI_BUTTON;
        controls[1].row    = 3;
        controls[1].column = 2;
        controls[1].label  = "&First";
        controls[1].id     = first_id;
        controls[2].kind   = TUI_BUTTON;
        controls[2].row    = 3;
        controls[2].column = 14;
        controls[2].label  = "&Second";
        controls[2].id     = second_id;
        d.title            = "Buttons";
        d.rows             = 6;
        d.columns          = 30;
        d.controls         = controls;
        d.count            = 3;
    }
};

}  // namespace

TEST(TuiFixes, AnyIdEndsADialog)
{
    Screen  s;
    Buttons b(-2, -1);

    s.key('f', TUI_MOD_ALT);
    EXPECT_EQ(tui_dialog_run(&s.screen, &b.d), -2);
    s.key('s', TUI_MOD_ALT);
    EXPECT_EQ(tui_dialog_run(&s.screen, &b.d), -1);

    // Esc without a cancel button gives TUI_DIALOG_ESCAPE, which no button's id is.
    s.key(27);
    EXPECT_EQ(tui_dialog_run(&s.screen, &b.d), TUI_DIALOG_ESCAPE);
}

TEST(TuiFixes, EscKeepsADialogWhoseCancelIsDisabled)
{
    Screen  s;
    Buttons b(1, 2);

    b.controls[1].is_default = true;
    b.controls[2].is_cancel  = true;
    b.controls[2].disabled   = true;
    s.key(27);
    s.key('\r');
    EXPECT_EQ(tui_dialog_run(&s.screen, &b.d), 1);
}

TEST(TuiFixes, TheFirstOfSeveralDefaults)
{
    Screen  s;
    Buttons b(1, 2);

    b.controls[1].is_default = b.controls[2].is_default = true;
    s.key('\r');
    EXPECT_EQ(tui_dialog_run(&s.screen, &b.d), 1);
}

TEST(TuiFixes, ADialogsKeysWithTheirModifiers)
{
    Screen               s;
    Buttons              b(1, 2);
    const tui_dialog_key keys[] = {
        {TUI_KEY_F1 + 4, 5,            0},
        {TUI_KEY_F1 + 4, 6, TUI_MOD_CTRL},
    };

    b.d.keys      = keys;
    b.d.key_count = 2;
    s.key(TUI_KEY_F1 + 4, TUI_MOD_SHIFT);
    s.key(TUI_KEY_F1 + 4, TUI_MOD_CTRL);
    EXPECT_EQ(tui_dialog_run(&s.screen, &b.d), 6) << "Shift+F5 is neither F5 nor Ctrl+F5";
    s.key(TUI_KEY_F1 + 4);
    EXPECT_EQ(tui_dialog_run(&s.screen, &b.d), 5);
}

TEST(TuiFixes, AFieldsCursor)
{
    Screen  s;
    Buttons b(1, 2);

    b.controls[1].is_default = true;

    // Typed at the cursor, which the arrows, Home and End move; Backspace takes the character before it, Del the one
    // at it.
    strcpy(b.text, "ace");
    s.key(TUI_KEY_LEFT);
    s.type("d");
    s.key(TUI_KEY_LEFT);
    s.key(TUI_KEY_LEFT);
    s.type("b");
    s.key(TUI_KEY_HOME);
    s.key(TUI_KEY_DELETE);
    s.type("A");
    s.key(TUI_KEY_END);
    s.key(8);
    s.type("E");
    s.key(TUI_KEY_RIGHT);
    s.type("!");
    s.key('\r');
    EXPECT_EQ(tui_dialog_run(&s.screen, &b.d), 1);
    EXPECT_STREQ(b.text, "AbcdE!");

    // A text longer than the field scrolls to keep the cursor in sight.
    strcpy(b.text, "0123456789ABCD");
    s.key(TUI_KEY_HOME);
    s.key(TUI_KEY_RIGHT);
    s.key(27);
    s.watch = "123456789";
    tui_dialog_run(&s.screen, &b.d);
    EXPECT_TRUE(s.seen) << "from the start after Home";
    b.d.focus            = 0;
    b.controls[0].cursor = strlen(b.text);
    tui_dialog_draw(&s.screen, &b.d);
    EXPECT_EQ(s.text(2, 3, 10), "56789ABCD ") << "the end, with a cell for the cursor";
}

TEST(TuiFixes, AFieldsCursorOverPairs)
{
    static const uint8_t cp932[] = {0x81, 0x9F, 0xE0, 0xFC, 0, 0};
    Screen               s(cp932);
    Buttons              b(1, 2);

    b.controls[1].is_default = true;

    // Left steps over a pair whole; a pair typed goes in at the cursor.
    strcpy(b.text, "a\x93\xFA"
                   "b");
    s.key(TUI_KEY_LEFT);
    s.key(TUI_KEY_LEFT);
    s.key(0x96);
    s.key(0x7B);
    s.key(TUI_KEY_DELETE);
    s.key('\r');
    EXPECT_EQ(tui_dialog_run(&s.screen, &b.d), 1);
    EXPECT_STREQ(b.text, "a\x96\x7B"
                         "b");
}

TEST(TuiFixes, ButtonsAndLabelsOfAWidth)
{
    Screen      s;
    tui_control controls[] = {
        {.kind = TUI_LABEL, .row = 1, .column = 2, .width = 5, .label = "A long &label"},
        {.kind = TUI_BUTTON, .row = 3, .column = 2, .width = 10, .label = "OK", .id = 1},
    };
    tui_dialog d = {
        .title = "Widths", .row = 0, .column = 0, .rows = 6, .columns = 30, .controls = controls, .count = 2};

    tui_dialog_draw(&s.screen, &d);
    EXPECT_EQ(s.text(2, 3, 7), "A lon  ");
    EXPECT_EQ(s.text(4, 3, 10), "<   OK   >");

    // The whole button is clicked.
    s.click(4, 11);
    EXPECT_EQ(tui_dialog_run(&s.screen, &d), 1);
}

TEST(TuiFixes, InsertTogglesOvertype)
{
    Screen  s;
    Buttons b(1, 2);

    b.controls[1].is_default = true;
    EXPECT_FALSE(s.screen.overtype) << "a screen opens inserting";

    // Insert toggles the screen's mode, which stays when the dialog ends; Shift and Ctrl with it do not.
    strcpy(b.text, "abc");
    s.key(TUI_KEY_INSERT);
    s.key(TUI_KEY_INSERT, TUI_MOD_SHIFT);
    s.key(TUI_KEY_INSERT, TUI_MOD_CTRL);
    s.key('\r');
    EXPECT_EQ(tui_dialog_run(&s.screen, &b.d), 1);
    EXPECT_TRUE(s.screen.overtype);
    EXPECT_STREQ(b.text, "abc");

    s.key(TUI_KEY_INSERT);
    s.key('\r');
    tui_dialog_run(&s.screen, &b.d);
    EXPECT_FALSE(s.screen.overtype);
}

TEST(TuiFixes, OvertypeReplacesAndAppends)
{
    Screen  s;
    Buttons b(1, 2);

    b.controls[1].is_default = true;
    s.screen.overtype        = true;

    // Over the characters at the cursor, then added past the end; Backspace and Del take characters away as ever.
    strcpy(b.text, "abcd");
    s.key(TUI_KEY_HOME);
    s.type("XY");
    s.key(TUI_KEY_END);
    s.type("ef");
    s.key(TUI_KEY_LEFT);
    s.key(TUI_KEY_LEFT);
    s.key(8);
    s.key('\r');
    EXPECT_EQ(tui_dialog_run(&s.screen, &b.d), 1);
    EXPECT_STREQ(b.text, "XYcef");

    // A full field still takes a character over another, but not one past its end.
    char full[5] = "1234";

    b.controls[0].text = full;
    b.controls[0].size = sizeof(full);
    s.key(TUI_KEY_LEFT);
    s.type("5");
    s.type("6");
    s.key('\r');
    tui_dialog_run(&s.screen, &b.d);
    EXPECT_STREQ(full, "1235");

    // The text selected is replaced whole, as when inserting.
    b.controls[0].text       = b.text;
    b.controls[0].size       = sizeof(b.text);
    b.controls[0].select_all = true;
    strcpy(b.text, "old");
    s.type("n");
    s.key('\r');
    tui_dialog_run(&s.screen, &b.d);
    EXPECT_STREQ(b.text, "n");
}

TEST(TuiFixes, OvertypeKeepsPairsWhole)
{
    static const uint8_t cp932[] = {0x81, 0x9F, 0xE0, 0xFC, 0, 0};
    Screen               s(cp932);
    Buttons              b(1, 2);

    b.controls[1].is_default = true;
    s.screen.overtype        = true;

    // A single byte over a pair takes the whole pair; a pair over a single byte takes that byte.
    strcpy(b.text, "\x93\xFA"
                   "ab");
    s.key(TUI_KEY_HOME);
    s.type("x");
    s.key(0x96);
    s.key(0x7B);
    s.key('\r');
    EXPECT_EQ(tui_dialog_run(&s.screen, &b.d), 1);
    EXPECT_STREQ(b.text, "x\x96\x7B"
                         "b");

    // A pair over a single byte needs a byte more: a full field takes no lead byte.
    char full[4] = "abc";

    b.controls[0].text = full;
    b.controls[0].size = sizeof(full);
    s.key(TUI_KEY_HOME);
    s.key(0x96);
    s.key('\r');
    tui_dialog_run(&s.screen, &b.d);
    EXPECT_STREQ(full, "abc");
}

TEST(TuiFixes, TheCursorsShapeShowsTheMode)
{
    Screen  s;
    Buttons b(1, 2);

    b.d.focus            = 0;
    b.controls[0].cursor = 3;
    strcpy(b.text, "abc");
    tui_dialog_draw(&s.screen, &b.d);
    EXPECT_EQ(s.cursor_shape, TUI_CURSOR_INSERT);

    s.screen.overtype = true;
    tui_dialog_draw(&s.screen, &b.d);
    EXPECT_EQ(s.cursor_shape, TUI_CURSOR_OVERTYPE);
    EXPECT_EQ(s.cursor_column, 3u + 3u) << "after the text";

    tui_cursor(&s.screen, 5, 7, true);
    EXPECT_EQ(s.cursor_shape, TUI_CURSOR_OVERTYPE);
    EXPECT_EQ(s.cursor_row, 5u);
    EXPECT_EQ(s.cursor_column, 7u);
    tui_cursor(&s.screen, 5, 80, true);
    EXPECT_EQ(s.cursor_shape, TUI_CURSOR_HIDDEN) << "off the screen";
    tui_cursor(&s.screen, 5, 7, false);
    EXPECT_EQ(s.cursor_shape, TUI_CURSOR_HIDDEN);

    // Insert in the dialog changes the shape at once.
    s.screen.overtype = false;
    s.key(TUI_KEY_INSERT);
    s.key(27);
    tui_dialog_run(&s.screen, &b.d);
    EXPECT_TRUE(s.screen.overtype);
}

TEST(TuiFixes, AFieldsEditingKeysComeBeforeTheDialogs)
{
    Screen               s;
    Buttons              b(1, 2);
    const tui_dialog_key keys[] = {
        {TUI_KEY_HOME, 5,            0},
        { TUI_KEY_END, 6,            0},
        {         'q', 7,            0},
        { TUI_KEY_END, 8, TUI_MOD_CTRL},
        {  TUI_KEY_F1, 9,            0},
    };

    b.controls[1].is_default = true;
    b.d.keys                 = keys;
    b.d.key_count            = 5;

    // With the field focused, Home, End and q edit it; Ctrl+End and F1 are the dialog's.
    strcpy(b.text, "bc");
    s.key(TUI_KEY_HOME);
    s.type("a");
    s.key(TUI_KEY_END);
    s.type("q");
    s.key(TUI_KEY_END, TUI_MOD_CTRL);
    EXPECT_EQ(tui_dialog_run(&s.screen, &b.d), 8);
    EXPECT_STREQ(b.text, "abcq");

    s.key(TUI_KEY_F1);
    EXPECT_EQ(tui_dialog_run(&s.screen, &b.d), 9);

    // Away from the field, they are the dialog's again.
    s.key('\t');
    s.key(TUI_KEY_HOME);
    EXPECT_EQ(tui_dialog_run(&s.screen, &b.d), 5);
    b.d.focus = 1;
    s.key('q');
    EXPECT_EQ(tui_dialog_run(&s.screen, &b.d), 7);
}

// EDIT's and RBASIC's syntax colours (D329): each class named, and read on the blue of their text.
TEST(Tui, SyntaxColours)
{
    for(int i = 0; i < TUI_SYNTAX_COUNT; i++)
    {
        ASSERT_NE(tui_syntax_names[i], nullptr);
        EXPECT_EQ(tui_syntax_colours[i] >> 4, 1) << tui_syntax_names[i];
        EXPECT_NE(tui_syntax_colours[i] & 15, 1) << tui_syntax_names[i];
    }

    EXPECT_EQ(tui_syntax_colours[TUI_SYNTAX_KEYWORD], 0x1F);
    EXPECT_EQ(tui_syntax_colours[TUI_SYNTAX_FUNCTION], 0x1B);
    EXPECT_EQ(tui_syntax_colours[TUI_SYNTAX_NUMBER], 0x1A);
    EXPECT_EQ(tui_syntax_colours[TUI_SYNTAX_STRING], 0x1E);
    EXPECT_EQ(tui_syntax_colours[TUI_SYNTAX_LABEL], 0x1D);
    EXPECT_EQ(tui_syntax_colours[TUI_SYNTAX_ERROR], 0x1C);
    EXPECT_EQ(tui_syntax_colours[TUI_SYNTAX_NAME], tui_theme_dos.desktop);
    EXPECT_EQ(tui_syntax_colours[TUI_SYNTAX_OPERATOR], tui_theme_dos.desktop);
    EXPECT_STREQ(tui_syntax_names[TUI_SYNTAX_DIRECTIVE], "Directives");
}