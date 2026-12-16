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
 * @file layout_tests.cpp
 * @brief Unit tests for the key translation, checked against IBM enhanced BIOS key codes.
 */

#include <cstring>

#include <gtest/gtest.h>

#include <kbd/layout.h>

namespace
{

uint16_t key(uint8_t code, uint32_t flags = 0) { return kbd_translate(&kbd_layout_us, code, flags); }

}  // namespace

TEST(Layout, TypingKeys)
{
    EXPECT_EQ(key(0x1E), 0x1E61);                   // a
    EXPECT_EQ(key(0x1E, KBD_LEFT_SHIFT), 0x1E41);   // A
    EXPECT_EQ(key(0x02), 0x0231);                   // 1
    EXPECT_EQ(key(0x02, KBD_RIGHT_SHIFT), 0x0221);  // !
    EXPECT_EQ(key(0x28, KBD_LEFT_SHIFT), 0x2822);   // "
    EXPECT_EQ(key(KEY_SPACE), 0x3920);
    EXPECT_EQ(key(KEY_ENTER), 0x1C0D);
    EXPECT_EQ(key(KEY_ESCAPE), 0x011B);
    EXPECT_EQ(key(KEY_BACKSPACE), 0x0E08);
    EXPECT_EQ(key(KEY_TAB), 0x0F09);
    EXPECT_EQ(key(KEY_TAB, KBD_LEFT_SHIFT), 0x0F00);
}

TEST(Layout, CapsLockAffectsLettersOnly)
{
    EXPECT_EQ(key(0x1E, KBD_CAPS_LOCK), 0x1E41);
    EXPECT_EQ(key(0x1E, KBD_CAPS_LOCK | KBD_LEFT_SHIFT), 0x1E61);
    EXPECT_EQ(key(0x02, KBD_CAPS_LOCK), 0x0231);
}

TEST(Layout, CtrlCombinations)
{
    EXPECT_EQ(key(0x2E, KBD_CTRL), 0x2E03);  // Ctrl+C
    EXPECT_EQ(key(0x1E, KBD_CTRL | KBD_LEFT_SHIFT), 0x1E01);
    EXPECT_EQ(key(0x03, KBD_CTRL), 0x0300);  // Ctrl+2: NUL
    EXPECT_EQ(key(0x07, KBD_CTRL), 0x071E);
    EXPECT_EQ(key(0x0C, KBD_CTRL), 0x0C1F);
    EXPECT_EQ(key(0x1A, KBD_CTRL), 0x1A1B);
    EXPECT_EQ(key(0x2B, KBD_CTRL), 0x2B1C);
    EXPECT_EQ(key(KEY_ENTER, KBD_CTRL), 0x1C0A);
    EXPECT_EQ(key(KEY_BACKSPACE, KBD_CTRL), 0x0E7F);
    EXPECT_EQ(key(KEY_TAB, KBD_CTRL), 0x9400);
    EXPECT_EQ(key(0x02, KBD_CTRL), 0x0000) << "Ctrl+1 has no code";
}

TEST(Layout, AltCombinations)
{
    EXPECT_EQ(key(0x1E, KBD_ALT), 0x1E00);
    EXPECT_EQ(key(0x02, KBD_ALT), 0x7800);  // Alt+1
    EXPECT_EQ(key(0x0B, KBD_ALT), 0x8100);  // Alt+0
    EXPECT_EQ(key(0x0D, KBD_ALT), 0x8300);  // Alt+=
    EXPECT_EQ(key(KEY_TAB, KBD_ALT), 0xA500);
    EXPECT_EQ(key(KEY_ENTER, KBD_ALT), 0x1C00);
    EXPECT_EQ(key(KEY_ESCAPE, KBD_ALT), 0x0100);
}

TEST(Layout, FunctionKeys)
{
    EXPECT_EQ(key(KEY_F1), 0x3B00);
    EXPECT_EQ(key(KEY_F10, KBD_LEFT_SHIFT), 0x5D00);
    EXPECT_EQ(key(KEY_F1, KBD_CTRL), 0x5E00);
    EXPECT_EQ(key(KEY_F10, KBD_ALT), 0x7100);
    EXPECT_EQ(key(KEY_F11), 0x8500);
    EXPECT_EQ(key(KEY_F12), 0x8600);
    EXPECT_EQ(key(KEY_F11, KBD_LEFT_SHIFT), 0x8700);
    EXPECT_EQ(key(KEY_F12, KBD_CTRL), 0x8A00);
    EXPECT_EQ(key(KEY_F12, KBD_ALT), 0x8C00);
}

TEST(Layout, KeypadFollowsNumLockAndShift)
{
    EXPECT_EQ(key(KEY_KEYPAD_7), 0x4700);
    EXPECT_EQ(key(KEY_KEYPAD_7, KBD_NUM_LOCK), 0x4737);
    EXPECT_EQ(key(KEY_KEYPAD_7, KBD_NUM_LOCK | KBD_LEFT_SHIFT), 0x4700);
    EXPECT_EQ(key(KEY_KEYPAD_7, KBD_LEFT_SHIFT), 0x4737);
    EXPECT_EQ(key(KEY_KEYPAD_PERIOD, KBD_NUM_LOCK), 0x532E);
    EXPECT_EQ(key(KEY_KEYPAD_4, KBD_CTRL), 0x7300);
    EXPECT_EQ(key(KEY_KEYPAD_7, KBD_ALT), 0x0000) << "Alt+keypad digits enter character codes";
    EXPECT_EQ(key(0x37), 0x372A);
    EXPECT_EQ(key(KEY_KEYPAD_MINUS), 0x4A2D);
    EXPECT_EQ(key(KEY_KEYPAD_PLUS, KBD_CTRL), 0x9000);
}

TEST(Layout, GreyKeys)
{
    EXPECT_EQ(key(KEY_UP), 0x48E0);
    EXPECT_EQ(key(KEY_HOME, KBD_CTRL), 0x77E0);
    EXPECT_EQ(key(KEY_DELETE, KBD_ALT), 0xA300);
    EXPECT_EQ(key(KEY_KEYPAD_ENTER), 0xE00D);
    EXPECT_EQ(key(KEY_KEYPAD_SLASH), 0xE02F);
    EXPECT_EQ(key(KEY_KEYPAD_ENTER, KBD_ALT), 0xA600);
}

TEST(Layout, ModifiersAndLocksProduceNothing)
{
    for(uint8_t k : {KEY_LEFT_SHIFT, KEY_RIGHT_SHIFT, KEY_LEFT_CTRL, KEY_LEFT_ALT, KEY_CAPS_LOCK, KEY_NUM_LOCK,
                     KEY_SCROLL_LOCK, KEY_RIGHT_CTRL, KEY_RIGHT_ALT, KEY_LEFT_WINDOWS, KEY_PRINT_SCREEN})
        EXPECT_EQ(key(k), 0) << std::hex << (int)k;
}

TEST(Layout, AltGrUsesTheThirdCharacter)
{
    kbd_layout layout        = kbd_layout_us;
    layout.has_alt_gr        = true;
    layout.keys[0x12].alt_gr = 0xEE;  // e with AltGr

    EXPECT_EQ(kbd_translate(&layout, 0x12, KBD_ALT | KBD_RIGHT_ALT_DOWN), 0x12EE);
    EXPECT_EQ(kbd_translate(&layout, 0x1E, KBD_ALT | KBD_RIGHT_ALT_DOWN), 0x0000);
    EXPECT_EQ(kbd_translate(&layout, 0x12, KBD_ALT | KBD_LEFT_ALT_DOWN), 0x1200) << "left Alt is still Alt";
}

TEST(Layout, PlanesStringsAndUserFlags)
{
    // The US layout with three planes: one needing user flag 1, a Ctrl plane, and an Alt plane.
    kbd_layout layout = kbd_layout_us;

    layout.plane_count = 3;
    layout.planes[0]   = {0, KBD_PLANE_CTRL | KBD_PLANE_ALT, 0x01, 0};
    layout.planes[1]   = {KBD_PLANE_CTRL, 0, 0, 0};
    layout.planes[2]   = {KBD_PLANE_ALT, 0, 0, 0};

    for(auto &key : layout.plane_chars)
        for(auto &value : key) value = KBD_COMMAND_DEFAULT;

    layout.plane_chars[0x10][0] = 0xE0;                 // A character with user flag 1
    layout.plane_chars[0x11][0] = KBD_STRING + 0;       // A string
    layout.plane_chars[0x12][0] = KBD_COMMAND_NOTHING;  // Nothing
    layout.plane_chars[0x13][1] = 0x12;                 // Ctrl+R gives Ctrl+R's own character
    layout.plane_chars[0x14][1] = KBD_COMMAND + 188;    // Ctrl+T turns user flag 1 on
    layout.plane_chars[0x14][2] = KBD_COMMAND + 180;    // and Alt+T off
    layout.plane_chars[0x02][2] = 0;                    // Alt+1 keeps its key code
    layout.string_count         = 1;
    layout.string_first[0]      = 0;
    layout.string_first[1]      = 3;
    std::memcpy(layout.string_chars, "abc", 3);

    uint32_t user = 1U << KBD_USER_FLAGS_SHIFT;

    EXPECT_EQ(kbd_translate(&layout, 0x10, 0), 0x1071);  // Without the flag: the normal plane
    EXPECT_EQ(kbd_translate(&layout, 0x10, user), 0x10E0);
    EXPECT_EQ(kbd_translate(&layout, 0x12, user), 0);
    EXPECT_EQ(kbd_translate(&layout, 0x15, user), 0x1579);  // A key the plane leaves alone

    const uint8_t *chars;

    EXPECT_EQ(kbd_string_key(&layout, 0x11, user), 0);
    EXPECT_EQ(kbd_string_key(&layout, 0x11, 0), -1);
    EXPECT_EQ(kbd_string(&layout, 0, &chars), 3u);
    EXPECT_EQ(std::memcmp(chars, "abc", 3), 0);
    EXPECT_EQ(kbd_translate(&layout, 0x11, user), 0);

    EXPECT_EQ(kbd_translate(&layout, 0x13, KBD_CTRL), 0x1312);
    EXPECT_EQ(kbd_translate(&layout, 0x02, KBD_ALT), 0x7800);

    EXPECT_EQ(kbd_command_key(&layout, 0x14, KBD_CTRL), 188);
    EXPECT_EQ(kbd_command_key(&layout, 0x14, KBD_ALT), 180);
    EXPECT_EQ(kbd_command_key(&layout, 0x14, 0), -1);
    EXPECT_EQ(kbd_user_flags(0, 188), user);
    EXPECT_EQ(kbd_user_flags(user | KBD_CAPS_LOCK, 180), (uint32_t)KBD_CAPS_LOCK);
    EXPECT_EQ(kbd_user_flags(0, 195), KBD_KANA_LOCK);
}