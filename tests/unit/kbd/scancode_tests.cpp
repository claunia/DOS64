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
 * @file scancode_tests.cpp
 * @brief Unit tests for the scan code decoders.
 */

#include <vector>

#include <gtest/gtest.h>

#include <kbd/scancode.h>

namespace
{

using Events = std::vector<std::pair<int, bool>>;

Events decode(bool set2, std::vector<uint8_t> bytes)
{
    kbd_decoder d{};
    Events      out;

    for(uint8_t b : bytes)
    {
        kbd_event e;

        if(set2 ? kbd_decode_set2(&d, b, &e) : kbd_decode_set1(&d, b, &e)) out.emplace_back(e.key, e.released);
    }

    return out;
}

}  // namespace

TEST(Set1, PlainKeys)
{
    std::vector<uint8_t> a_key   = {0x1E, 0x9E};
    std::vector<uint8_t> shifted = {KEY_LEFT_SHIFT, 0x1E, 0x9E, 0xAA};

    EXPECT_EQ(decode(false, a_key), (Events{
                                        {0x1E, false},
                                        {0x1E,  true}
    }));
    EXPECT_EQ(decode(false, shifted),
              (Events{
                  {KEY_LEFT_SHIFT, false},
                  {          0x1E, false},
                  {          0x1E,  true},
                  {KEY_LEFT_SHIFT,  true}
    }))
        << "0xAA releases the left Shift key";
}

TEST(Set1, ExtendedKeys)
{
    EXPECT_EQ(decode(false,
                     {
                         0xE0, 0x48, 0xE0, 0xC8
    }),
              (Events{{KEY_UP, false}, {KEY_UP, true}}));
    EXPECT_EQ(decode(false,
                     {
                         0xE0, 0x1D, 0xE0, 0x9D
    }),
              (Events{{KEY_RIGHT_CTRL, false}, {KEY_RIGHT_CTRL, true}}));
}

TEST(Set1, FakeShiftsAreIgnored)
{
    // Print Screen: E0 2A E0 37, released with E0 B7 E0 AA.
    EXPECT_EQ(decode(false,
                     {
                         0xE0, 0x2A, 0xE0, 0x37, 0xE0, 0xB7, 0xE0, 0xAA
    }),
              (Events{{KEY_PRINT_SCREEN, false}, {KEY_PRINT_SCREEN, true}}));
}

TEST(Set1, PauseIsOnePress)
{
    EXPECT_EQ(decode(false,
                     {
                         0xE1, 0x1D, 0x45, 0xE1, 0x9D, 0xC5, 0x1E
    }),
              (Events{{KEY_PAUSE, false}, {0x1E, false}}));
}

TEST(Set1, ControllerAnswersAreNotKeys) { EXPECT_TRUE(decode(false, {0xFA, 0xEE, 0x00, 0xFF}).empty()); }

TEST(Set1, KeysBeyondF12)
{
    // The Japanese and ABNT keys, pressed and released; the releases of Yen and the ABNT separator look like the
    // keyboard's answers 0xFD and 0xFE, which the driver takes before they reach the decoder.
    EXPECT_EQ(decode(false,
                     {
                         0x70, 0xF0, 0x79, 0xF9, 0x7B, 0xFB, 0x73, 0xF3, 0x7D, 0xFD, 0x7E, 0xFE
    }),
              (Events{{KEY_HIRAGANA, false},
                      {KEY_HIRAGANA, true},
                      {KEY_HENKAN, false},
                      {KEY_HENKAN, true},
                      {KEY_MUHENKAN, false},
                      {KEY_MUHENKAN, true},
                      {KEY_RO, false},
                      {KEY_RO, true},
                      {KEY_YEN, false},
                      {KEY_YEN, true},
                      {KEY_KEYPAD_ABNT, false},
                      {KEY_KEYPAD_ABNT, true}}));
}

TEST(Set2, PlainKeysAndReleases)
{
    // A down, A up, Space, Escape.
    EXPECT_EQ(decode(true,
                     {
                         0x1C, 0xF0, 0x1C, 0x29, 0x76
    }),
              (Events{{0x1E, false}, {0x1E, true}, {KEY_SPACE, false}, {KEY_ESCAPE, false}}));
}

TEST(Set2, ExtendedKeysAndFakeShifts)
{
    EXPECT_EQ(decode(true,
                     {
                         0xE0, 0x75, 0xE0, 0xF0, 0x75
    }),
              (Events{{KEY_UP, false}, {KEY_UP, true}}));
    EXPECT_EQ(decode(true,
                     {
                         0xE0, 0x12, 0xE0, 0x7C, 0xE0, 0xF0, 0x7C, 0xE0, 0xF0, 0x12
    }),
              (Events{{KEY_PRINT_SCREEN, false}, {KEY_PRINT_SCREEN, true}}));
    EXPECT_EQ(decode(true,
                     {
                         0xE0, 0x1F
    }),
              (Events{{KEY_LEFT_WINDOWS, false}}));
    EXPECT_EQ(decode(true,
                     {
                         0xE0, 0x4A
    }),
              (Events{{KEY_KEYPAD_SLASH, false}}));
}

TEST(Set2, PauseIsOnePress)
{
    EXPECT_EQ(decode(true,
                     {
                         0xE1, 0x14, 0x77, 0xE1, 0xF0, 0x14, 0xF0, 0x77, 0x16
    }),
              (Events{{KEY_PAUSE, false}, {0x02, false}}));
}

TEST(Set2, MatchesSet1ForEveryTranslatedKey)
{
    // Function keys, the top row and the keypad, in set 2, against their set 1 codes.
    std::vector<std::pair<uint8_t, uint8_t>> keys = {
        {0x05,          KEY_F1},
        {0x07,         KEY_F12},
        {0x78,         KEY_F11},
        {0x83,            0x41},
        {0x0E,            0x29},
        {0x66,   KEY_BACKSPACE},
        {0x5A,       KEY_ENTER},
        {0x77,    KEY_NUM_LOCK},
        {0x7E, KEY_SCROLL_LOCK},
        {0x70,    KEY_KEYPAD_0},
        {0x61,       KEY_102ND},
        {0x13,    KEY_HIRAGANA},
        {0x51,          KEY_RO},
        {0x64,      KEY_HENKAN},
        {0x67,    KEY_MUHENKAN},
        {0x6A,         KEY_YEN},
        {0x6D, KEY_KEYPAD_ABNT}
    };

    for(auto [set2, set1] : keys)
        EXPECT_EQ(decode(true,
                         {
                             set2
        }),
                  (Events{{set1, false}}))
            << std::hex << (int)set2;
}

TEST(Set2, UnknownCodesAreDropped) { EXPECT_TRUE(decode(true, {0x02, 0x60}).empty()); }