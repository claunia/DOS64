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
 * @file serialkeys_tests.cpp
 * @brief Tests of SerialKeys: characters, key names, hold, lock, combine, the mouse's commands, the speed, and the
 *        resets by NULs and by errors.
 */

#include <cstdio>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "console/access.h"
#include "console/serialkeys.h"

namespace
{

/** SerialKeys, with what it gives out as text: "+1E" and "-1E" for keys, and the mouse's, speed's and sounds'. */
struct Aid
{
    serialkeys               sk;
    std::vector<std::string> out;

    Aid()
    {
        serialkeys_outputs o{};

        o.key = [](void *c, uint8_t k, bool released)
        {
            char text[8];

            snprintf(text, sizeof(text), "%c%02X", released ? '-' : '+', k);
            static_cast<Aid *>(c)->out.push_back(text);
        };
        o.mouse_move = [](void *c, int32_t dx, int32_t dy)
        { static_cast<Aid *>(c)->out.push_back("move " + std::to_string(dx) + " " + std::to_string(dy)); };
        o.mouse_goto = [](void *c, int32_t x, int32_t y)
        { static_cast<Aid *>(c)->out.push_back("goto " + std::to_string(x) + " " + std::to_string(y)); };
        o.mouse_buttons = [](void *c, uint8_t b)
        { static_cast<Aid *>(c)->out.push_back("buttons " + std::to_string(b)); };
        o.mouse_anchor = [](void *c) { static_cast<Aid *>(c)->out.push_back("anchor"); };
        o.baud         = [](void *c, uint32_t b) { static_cast<Aid *>(c)->out.push_back("baud " + std::to_string(b)); };
        o.sound        = [](void *c, bool reset) { static_cast<Aid *>(c)->out.push_back(reset ? "LONG" : "SHORT"); };
        o.context      = this;
        serialkeys_init(&sk, &o);
    }

    /** Sends @p text, "\e" being the escape. */
    void Send(const std::string &text)
    {
        for(char c : text) serialkeys_byte(&sk, (uint8_t)c, false);
    }

    std::vector<std::string> Take()
    {
        std::vector<std::string> taken;

        taken.swap(out);
        return taken;
    }
};

using Out = std::vector<std::string>;

TEST(SerialKeys, Characters)
{
    Aid a;

    a.Send("hi");
    EXPECT_EQ(a.Take(), (Out{"+23", "-23", "+17", "-17"}));

    // Capitals and shifted symbols with Shift; carriage return is Enter, and the line feed after it nothing.
    a.Send("A*\r\n");
    EXPECT_EQ(a.Take(), (Out{"+2A", "+1E", "-1E", "-2A", "+2A", "+09", "-09", "-2A", "+1C", "-1C"}));
}

TEST(SerialKeys, KeyNames)
{
    Aid a;

    a.Send("\x1b"
           "enter.\x1b"
           "F12.\x1b"
           "kpright.\x1b"
           "up.");
    EXPECT_EQ(a.Take(), (Out{"+1C", "-1C", "+58", "-58", "+4D", "-4D", "+C8", "-C8"}));

    // A name it does not know beeps, and what follows works.
    a.Send("\x1b"
           "frobnicate.x");
    EXPECT_EQ(a.Take(), (Out{"SHORT", "+2D", "-2D"}));
}

TEST(SerialKeys, Hold)
{
    Aid a;

    // Shift is down for the next key only.
    a.Send("\x1b,hold,shift.ab");
    EXPECT_EQ(a.Take(), (Out{"+2A", "+1E", "-1E", "-2A", "+30", "-30"}));

    // Ctrl and Alt for Del: both go up after it, the last first.
    a.Send("\x1b,hold,ctrl.\x1b,hold,alt.\x1b"
           "delete.");
    EXPECT_EQ(a.Take(), (Out{"+1D", "+38", "+D3", "-D3", "-38", "-1D"}));
}

TEST(SerialKeys, LockAndRelease)
{
    Aid a;

    a.Send("\x1b,lock,kpright.");
    EXPECT_EQ(a.Take(), (Out{"+4D"}));
    a.Send("x");
    EXPECT_EQ(a.Take(), (Out{"+2D", "-2D"}));
    a.Send("\x1b,rel.");
    EXPECT_EQ(a.Take(), (Out{"-4D"}));
}

TEST(SerialKeys, Combine)
{
    Aid a;

    a.Send("\x1b,combine,shift,ctrl,enter.");
    EXPECT_EQ(a.Take(), (Out{"+2A", "+1D", "+1C", "-1C", "-1D", "-2A"}));

    a.Send("\x1b,combine,ctrl,c.");
    EXPECT_EQ(a.Take(), (Out{"+1D", "+2E", "-2E", "-1D"}));

    // Six keys are too many.
    a.Send("\x1b,combine,a,b,c,d,e,f.");
    EXPECT_EQ(a.Take(), (Out{"SHORT"}));
}

TEST(SerialKeys, Mouse)
{
    Aid a;

    a.Send("\x1b,move,+10,-20.\x1b,move,0,+5.");
    EXPECT_EQ(a.Take(), (Out{"move 10 -20", "move 0 5"}));

    a.Send("\x1b,click,left.\x1b,dblclick,right.\x1b,click,left,right.");
    EXPECT_EQ(a.Take(), (Out{"buttons 1", "buttons 0", "buttons 2", "buttons 0", "buttons 2", "buttons 0", "buttons 3",
                             "buttons 0"}));

    // A button locked stays down through the clicks of the other, until mourel.
    a.Send("\x1b,moulock,left.\x1b,click,right.\x1b,mourel.");
    EXPECT_EQ(a.Take(), (Out{"buttons 1", "buttons 3", "buttons 1", "buttons 0"}));

    a.Send("\x1b,goto,+20,+25.\x1b"
           "moureset.\x1b,mouanchor.");
    EXPECT_EQ(a.Take(), (Out{"goto 20 25", "buttons 0", "goto 0 0", "anchor"}));

    a.Send("\x1b,click,middle.\x1b,move,10.");
    EXPECT_EQ(a.Take(), (Out{"SHORT", "SHORT"}));
}

TEST(SerialKeys, SpeedAndResets)
{
    Aid a;

    a.Send("\x1b,baudrate,9600.\x1b,baudrate,1000.");
    EXPECT_EQ(a.Take(), (Out{"baud 9600", "SHORT"}));

    // Three NULs let go of what is held and go back to 300 baud; two do nothing.
    a.Send("\x1b,lock,a.");
    a.Take();
    a.Send(std::string(2, '\0') + "b");
    EXPECT_EQ(a.Take(), (Out{"+30", "-30"}));
    a.Send(std::string(3, '\0'));
    EXPECT_EQ(a.Take(), (Out{"-1E", "baud 300"}));

    // A byte with an error beeps short; three in a row reset it, with a long beep.
    serialkeys_byte(&a.sk, 'x', true);
    a.Send("y");
    serialkeys_byte(&a.sk, 'x', true);
    serialkeys_byte(&a.sk, 'x', true);
    serialkeys_byte(&a.sk, 'x', true);
    EXPECT_EQ(a.Take(), (Out{"SHORT", "+15", "-15", "SHORT", "SHORT", "baud 300", "LONG"}));
}

}  // namespace