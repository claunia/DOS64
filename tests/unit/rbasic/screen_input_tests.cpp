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
 * @file screen_input_tests.cpp
 * @brief The keyboard: INPUT and LINE INPUT on the screen, their line editor, INKEY$, INPUT$ and SLEEP.
 *
 * Measured on QBasic 1.1 by qbasic/SCREEN5.BAS, with keys typed at it: the screens are what it showed, the values
 * what it read. QBasic in the measuring machine took each grey cursor key twice (the keypad's once), so the keys
 * pressed there are given here as QBasic took them.
 */

#include <gtest/gtest.h>

#include "screen_helpers.h"

namespace
{

std::string input_string(Console &t, const std::string &prompt, bool question, bool same_line = false)
{
    rb_type         type = RB_STRING;
    rbs_input_value v{};
    EXPECT_EQ(rbs_input(&t.c, prompt.empty() ? nullptr : reinterpret_cast<const uint8_t *>(prompt.data()),
                        prompt.size(), question, same_line, 1, &type, &v),
              0);
    return std::string(reinterpret_cast<const char *>(v.text), v.length);
}

/** INPUT into numeric variables of a type. */
std::vector<double> input_numbers(Console &t, rb_type type, size_t count)
{
    std::vector<rb_type>         types(count, type);
    std::vector<rbs_input_value> values(count);
    EXPECT_EQ(rbs_input(&t.c, nullptr, 0, true, false, count, types.data(), values.data()), 0);
    std::vector<double> out;
    for(auto &v : values) out.push_back(rbrt_value(v.number));
    return out;
}

std::string line_input(Console &t, const std::string &prompt, bool same_line = false)
{
    const uint8_t *text;
    size_t         length;
    EXPECT_EQ(rbs_line_input(&t.c, prompt.empty() ? nullptr : reinterpret_cast<const uint8_t *>(prompt.data()),
                             prompt.size(), same_line, &text, &length),
              0);
    return std::string(reinterpret_cast<const char *>(text), length);
}

}  // namespace

TEST(RbasicScreenInput, PromptForms)
{
    {
        Console t;
        t.type("hello\n");
        EXPECT_EQ(input_string(t, "Name", true), "hello");
        EXPECT_EQ(t.dump(), "1:Name? hello");
        EXPECT_EQ(rbs_csrlin(&t.c), 2);
        EXPECT_EQ(rbs_pos(&t.c), 1);
    }
    {
        Console t;
        t.type("hi\n");
        EXPECT_EQ(input_string(t, "Name", false), "hi");
        EXPECT_EQ(t.dump(), "1:Namehi");
    }
    {
        Console t;
        t.type("x\n");
        EXPECT_EQ(input_string(t, "", true), "x");
        EXPECT_EQ(t.dump(), "1:? x");
    }
    {
        /* INPUT ; keeps the cursor after what was typed. */
        Console t;
        t.type("semi\n");
        EXPECT_EQ(input_string(t, "Q", true, true), "semi");
        t.item("after");
        EXPECT_EQ(t.dump(), "1:Q? semiafter");
        EXPECT_EQ(rbs_pos(&t.c), 13);
    }
    {
        Console t;
        t.type("a, \"b\" ,c\n");
        EXPECT_EQ(line_input(t, "LI> "), "a, \"b\" ,c");
        EXPECT_EQ(t.dump(), "1:LI> a, \"b\" ,c");
        EXPECT_EQ(rbs_csrlin(&t.c), 2);
    }
    {
        Console t;
        t.type("\n");
        EXPECT_EQ(line_input(t, ""), "");
        EXPECT_EQ(t.dump(), "");
        EXPECT_EQ(rbs_csrlin(&t.c), 2);
    }
    {
        Console t;
        t.type("semi\n");
        EXPECT_EQ(line_input(t, "", true), "semi");
        t.item("z");
        EXPECT_EQ(t.dump(), "1:semiz");
        EXPECT_EQ(rbs_pos(&t.c), 6);
    }
}

TEST(RbasicScreenInput, RedoFromStart)
{
    {
        Console t;
        t.type("abc\n12\n");
        EXPECT_EQ(input_numbers(t, RB_SINGLE, 1), std::vector<double>{12});
        EXPECT_EQ(t.dump(), "1:? abc\n3:Redo from start\n4:? 12");
        EXPECT_EQ(rbs_csrlin(&t.c), 5);
    }
    {
        Console t;
        t.type("40000\n5\n");
        EXPECT_EQ(input_numbers(t, RB_INTEGER, 1), std::vector<double>{5});
        EXPECT_EQ(t.dump(), "1:? 40000\n3:Overflow\n4:Redo from start\n5:? 5");
        EXPECT_EQ(rbs_csrlin(&t.c), 6);
    }
    {
        Console t;
        t.type("1\n1,2\n");
        EXPECT_EQ(input_numbers(t, RB_SINGLE, 2), (std::vector<double>{1, 2}));
        EXPECT_EQ(t.dump(), "1:? 1\n3:Redo from start\n4:? 1,2");
    }
    {
        Console t;
        t.type("1,2\n3\n");
        EXPECT_EQ(input_numbers(t, RB_SINGLE, 1), std::vector<double>{3});
        EXPECT_EQ(t.dump(), "1:? 1,2\n3:Redo from start\n4:? 3");
    }
    {
        /* An empty line is 0. */
        Console t;
        t.type("\n");
        EXPECT_EQ(input_numbers(t, RB_SINGLE, 1), std::vector<double>{0});
        EXPECT_EQ(t.dump(), "1:?");
    }
    {
        Console t;
        t.type("hi\nhi,5\n");
        rb_type         types[2] = {RB_STRING, RB_SINGLE};
        rbs_input_value v[2]{};
        EXPECT_EQ(rbs_input(&t.c, nullptr, 0, true, false, 2, types, v), 0);
        EXPECT_EQ(std::string(reinterpret_cast<const char *>(v[0].text), v[0].length), "hi");
        EXPECT_EQ(rbrt_value(v[1].number), 5);
        EXPECT_EQ(t.dump(), "1:? hi\n3:Redo from start\n4:? hi,5");
    }
    {
        /* Quotes keep commas, spaces around an unquoted string go. */
        Console t;
        t.type("\"x,y\", z\n");
        rb_type         types[2] = {RB_STRING, RB_STRING};
        rbs_input_value v[2]{};
        EXPECT_EQ(rbs_input(&t.c, nullptr, 0, true, false, 2, types, v), 0);
        EXPECT_EQ(std::string(reinterpret_cast<const char *>(v[0].text), v[0].length), "x,y");
        EXPECT_EQ(std::string(reinterpret_cast<const char *>(v[1].text), v[1].length), "z");
    }
}

TEST(RbasicScreenInput, EditingKeys)
{
    {
        /* Overwriting is the default. */
        Console t;
        t.type("abcdef").press({RBS_KEY_LEFT, RBS_KEY_LEFT, RBS_KEY_LEFT, RBS_KEY_LEFT}).type("X\n");
        EXPECT_EQ(input_string(t, "", true), "abXdef");
    }
    {
        Console t;
        t.type("abcdef").press(
            {RBS_KEY_HOME, RBS_KEY_HOME, RBS_KEY_DELETE, RBS_KEY_DELETE, RBS_KEY_END, RBS_KEY_END, 8});
        t.type("\n");
        EXPECT_EQ(input_string(t, "", true), "cde");
    }
    {
        /* Ins twice is overwriting again. */
        Console t;
        t.type("abcdef").press({RBS_KEY_INSERT, RBS_KEY_INSERT});
        for(int i = 0; i < 6; i++) t.press({RBS_KEY_LEFT});
        t.type("XY\n");
        EXPECT_EQ(input_string(t, "", true), "XYcdef");
    }
    {
        Console t;
        t.type("abc def ghi")
            .press({RBS_KEY_LEFT, RBS_KEY_LEFT, RBS_KEY_CTRL_LEFT, RBS_KEY_CTRL_LEFT, RBS_KEY_CTRL_LEFT,
                    RBS_KEY_CTRL_LEFT})
            .type("Z\n");
        EXPECT_EQ(input_string(t, "", true), "Zbc def ghi");
    }
    {
        /* Esc empties the line. */
        Console t;
        t.type("abcdef").press({RBS_KEY_LEFT, RBS_KEY_LEFT, RBS_KEY_LEFT, 27}).type("q\n");
        EXPECT_EQ(input_string(t, "", true), "q");
        EXPECT_EQ(t.waits[8], 107);
        EXPECT_EQ(t.waits[9], 106);
        EXPECT_EQ(t.waits[10], 103);
        EXPECT_EQ(t.dump(), "1:? q");
    }
    {
        Console t;
        t.type("abcdef").press({RBS_KEY_HOME, RBS_KEY_RIGHT, RBS_KEY_RIGHT, RBS_KEY_CTRL_END}).type("w");
        t.press({RBS_KEY_HOME, RBS_KEY_INSERT}).type("Q").press({RBS_KEY_INSERT}).type("R");
        t.press({RBS_KEY_END}).type(" xy z").press({RBS_KEY_HOME, RBS_KEY_CTRL_RIGHT, RBS_KEY_CTRL_RIGHT});
        t.press({RBS_KEY_CTRL_RIGHT, RBS_KEY_CTRL_LEFT, RBS_KEY_CTRL_LEFT, 8, RBS_KEY_DELETE}).type("\n");
        EXPECT_EQ(input_string(t, "", true), "QRbwy z");
        EXPECT_EQ(t.dump(), "1:? QRbwy z");
        /* Where the cursor was before each key, as QBasic showed it where it was looked at. */
        const int at[] = {
            103, 104, 105, 106, 107, 108, /* abcdef */
            109, 103, 104, 105, 105,      /* Home, Right, Right, Ctrl+End, w */
            106, 103, 103, 104, 104,      /* Home, Ins, Q, Ins, R */
            105, 107, 108, 109, 110, 111, /* End, " xy z" */
            112, 103, 108, 111,           /* Home, Ctrl+Right three times */
            112, 111, 108, 107, 107,      /* Ctrl+Left twice, Backspace, Del, Enter */
        };
        ASSERT_EQ(t.waits.size(), sizeof(at) / sizeof(at[0]));
        for(size_t i = 0; i < t.waits.size(); i++) EXPECT_EQ(t.waits[i], at[i]) << i;
    }
    {
        /* Tab: spaces to the next multiple of 8 characters of the line. */
        Console t;
        t.type("a\tb\n");
        EXPECT_EQ(input_string(t, "", true), "a       b");
        EXPECT_EQ(t.dump(), "1:? a       b");
    }
    {
        /* A function key types its text. */
        Console t;
        t.key(1, "fk");
        t.press({RBS_KEY_F1}).type("\n");
        EXPECT_EQ(input_string(t, "", true), "fk");
    }
}

TEST(RbasicScreenInput, LinesLongerThanTheScreen)
{
    {
        Console     t;
        std::string typed = "0123456789012345678901234567890123456789012345678901234567890123456789012345678901234";
        t.type(typed).press({RBS_KEY_HOME}).type("\n");
        EXPECT_EQ(input_string(t, "", true), typed);
        EXPECT_EQ(t.dump(), "1:? " + typed.substr(0, 78) + "\n2:" + typed.substr(78));
        EXPECT_EQ(t.waits[typed.size()], 208);
        EXPECT_EQ(t.waits[typed.size() + 1], 103);
        EXPECT_EQ(rbs_csrlin(&t.c), 3);
    }
    {
        Console t;
        t.locate(1, 75);
        t.type("abcdefghij\n");
        EXPECT_EQ(input_string(t, "", true), "abcdefghij");
        EXPECT_EQ(t.dump(),
                  "1:                                                                          ? abcd\n2:efghij");
        EXPECT_EQ(rbs_csrlin(&t.c), 3);
    }
    {
        /* At the view's bottom, Enter scrolls. */
        Console t;
        t.locate(20, 1);
        t.item("STEP");
        t.locate(24, 1);
        t.type("bottom\n");
        EXPECT_EQ(input_string(t, "", true), "bottom");
        EXPECT_EQ(t.dump(), "19:STEP\n23:? bottom");
        EXPECT_EQ(rbs_csrlin(&t.c), 24);
    }
}

TEST(RbasicScreenInput, InkeyGivesKeysAndFunctionKeyTexts)
{
    Console t;
    t.key(1, "fk");
    t.press({'a',
             'A',
             13,
             27,
             RBS_KEY_F1,
             RBS_KEY_EXT | 60,
             RBS_KEY_F11,
             RBS_KEY_UP,
             1,
             RBS_KEY_EXT | 30,
             RBS_KEY_EXT | 15,
             RBS_KEY_CTRL_LEFT,
             RBS_KEY_HOME,
             RBS_KEY_DELETE,
             RBS_KEY_INSERT,
             RBS_KEY_EXT | 73,
             RBS_KEY_F12,
             RBS_KEY_EXT | 94,
             RBS_KEY_EXT | 120,
             8,
             9,
             10,
             RBS_KEY_EXT | 84,
             RBS_KEY_EXT | 140,
             'q'});
    const char *expected[] = {"97",   "65",    "13",   "27",    "102",  "107",  "0 60",  "0 133", "0 72",
                              "1",    "0 30",  "0 15", "0 115", "0 71", "0 83", "0 82",  "0 73",  "0 134",
                              "0 94", "0 120", "8",    "9",     "10",   "0 84", "0 140", "113"};
    for(const char *e : expected)
    {
        uint8_t key[2];
        size_t  length;
        rbs_inkey(&t.c, key, &length);
        std::string got;
        for(size_t i = 0; i < length; i++) got += (i ? " " : "") + std::to_string(key[i]);
        EXPECT_EQ(got, e);
    }
    uint8_t key[2];
    size_t  length;
    rbs_inkey(&t.c, key, &length);
    EXPECT_EQ(length, 0u);
}

TEST(RbasicScreenInput, InputCharsTakesBytesWithoutEcho)
{
    Console t;
    t.type("x\ty");
    uint8_t out[3];
    EXPECT_EQ(rbs_input_chars(&t.c, 3, out), 0);
    EXPECT_EQ(out[0], 'x');
    EXPECT_EQ(out[1], 9);
    EXPECT_EQ(out[2], 'y');
    EXPECT_EQ(t.dump(), "");
    EXPECT_EQ(rbs_csrlin(&t.c), 1);
    EXPECT_EQ(rbs_pos(&t.c), 1);
    /* An extended key is two bytes, which may go to two INPUT$. */
    t.press({RBS_KEY_UP});
    EXPECT_EQ(rbs_input_chars(&t.c, 1, out), 0);
    EXPECT_EQ(out[0], 0);
    EXPECT_EQ(rbs_input_chars(&t.c, 1, out), 0);
    EXPECT_EQ(out[0], 72);
    EXPECT_EQ(rbs_input_chars(&t.c, 0, out), RB_ERR_ILLEGAL_FUNCTION_CALL);
}

TEST(RbasicScreenInput, SleepWaitsForAKeyOrSeconds)
{
    Console t;
    rbs_sleep(&t.c, true, 3);
    rbs_sleep(&t.c, false, 0);
    rbs_sleep(&t.c, true, 0);
    rbs_sleep(&t.c, true, -1);
    EXPECT_EQ(t.sleeps, (std::vector<long>{3000, -1, -1, -1}));
}

/*
 * Ctrl+Break, and Ctrl+C, while INPUT or LINE INPUT reads a line, measured on QBasic 1.1 in its IDE: the line is not
 * read, what was typed stays on the screen and the cursor stays after it, on its row.
 */
TEST(RbasicScreenInput, BreakStopsTheLine)
{
    for(int key : {RBS_KEY_BREAK, 3})
    {
        Console t;
        t.type("123").press({key});
        rb_type         type = RB_SINGLE;
        rbs_input_value v{};
        EXPECT_EQ(rbs_input(&t.c, reinterpret_cast<const uint8_t *>("x"), 1, true, false, 1, &type, &v), RBS_BREAK);
        EXPECT_EQ(t.dump(), "1:x? 123");
        EXPECT_EQ(rbs_csrlin(&t.c), 1);
        EXPECT_EQ(rbs_pos(&t.c), 7);
        EXPECT_TRUE(t.keys.empty());
    }
    for(int key : {RBS_KEY_BREAK, 3})
    {
        Console t;
        // Where the cursor was in the line does not matter: it goes after what was typed
        t.type("new").press({RBS_KEY_LEFT, RBS_KEY_LEFT, key});
        const uint8_t *text;
        size_t         length;
        EXPECT_EQ(rbs_line_input(&t.c, reinterpret_cast<const uint8_t *>("l"), 1, false, &text, &length), RBS_BREAK);
        EXPECT_EQ(t.dump(), "1:lnew");
        EXPECT_EQ(rbs_pos(&t.c), 5);
    }
}

/* INKEY$ and INPUT$ never see Ctrl+Break, and take Ctrl+C as CHR$(3) (measured). */
TEST(RbasicScreenInput, KeysWithoutTheBreak)
{
    Console t;
    t.press({RBS_KEY_BREAK, 'z', RBS_KEY_BREAK, 3});
    uint8_t out[2];
    EXPECT_EQ(rbs_input_chars(&t.c, 2, out), 0);
    EXPECT_EQ(out[0], 'z');
    EXPECT_EQ(out[1], 3);
    t.press({RBS_KEY_BREAK});
    uint8_t key[2];
    size_t  length = 9;
    rbs_inkey(&t.c, key, &length);
    EXPECT_EQ(length, 0u);
    t.press({RBS_KEY_BREAK, 3});
    rbs_inkey(&t.c, key, &length);
    ASSERT_EQ(length, 1u);
    EXPECT_EQ(key[0], 3);
}