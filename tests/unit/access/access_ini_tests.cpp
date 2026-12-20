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
 * @file access_ini_tests.cpp
 * @brief Tests of ACCESS.INI: written and read back, SlowKeys and BounceKeys kept off, and wrong values left out.
 */

#include <cstring>
#include <string>

#include <gtest/gtest.h>

#include "settings.h"

namespace
{

dos64_access_settings Defaults()
{
    dos64_access_settings s{};

    s.size                  = sizeof(s);
    s.sticky_sound_on_off   = 1;
    s.sticky_sound_modifier = 1;
    s.sticky_two_keys_off   = 1;
    s.sticky_lock           = 1;
    s.mouse_sound           = 1;
    s.toggle_sound_on_off   = 1;
    s.response_sound        = 1;
    s.slow_click            = 1;
    s.show_note             = 1;
    s.serial_port           = 1;
    s.timeout_sound         = 1;
    s.mouse_speed           = 80;
    s.mouse_ramp            = 1000;
    s.repeat_rate           = 1000;
    s.repeat_delay          = 1000;
    s.slow                  = 1000;
    s.serial_baud           = 300;
    s.timeout_minutes       = 10;
    return s;
}

TEST(AccessIni, WrittenAndReadBack)
{
    dos64_access_settings s = Defaults();
    char                  text[4096];

    s.sticky          = 1;
    s.mouse           = 1;
    s.mouse_speed     = 360;
    s.mouse_ramp      = 4000;
    s.response        = 1;
    s.repeat_rate     = 250;
    s.repeat_delay    = 2000;
    s.serial          = 1;
    s.serial_port     = 3;
    s.serial_baud     = 9600;
    s.show_note       = 0;
    s.show_flash      = 1;
    s.timeout         = 1;
    s.timeout_minutes = 30;

    size_t length = access_ini_write(&s, text, sizeof(text));

    ASSERT_GT(length, 0u);
    EXPECT_NE(std::string(text, length).find("[MouseKeys]\r\nOn=Yes\r\n"), std::string::npos);

    dos64_access_settings back = Defaults();

    access_ini_read(text, length, &back);

    // SlowKeys's acceptance delay is kept off; everything else comes back.
    s.slow = 0;
    EXPECT_EQ(std::memcmp(&s, &back, sizeof(s)), 0);
}

TEST(AccessIni, SlowAndBounceKeysAreKeptOff)
{
    dos64_access_settings s = Defaults();
    char                  text[4096];

    s.slow   = 2000;
    s.bounce = 500;

    size_t      length  = access_ini_write(&s, text, sizeof(text));
    std::string written = std::string(text, length);

    EXPECT_NE(written.find("AcceptanceDelay=0\r\n"), std::string::npos);
    EXPECT_NE(written.find("Debounce=0\r\n"), std::string::npos);
}

TEST(AccessIni, WrongValuesAreLeftOut)
{
    dos64_access_settings s = Defaults();
    const char text[]       = "[stickykeys]\nOn=Yes\nLock=perhaps\n[MouseKeys]\nMaxSpeed=5000\n"
                              "[SerialKeys]\nBaud=1000\nPort=9\n[TimeOut]\nMinutes=15 ; a comment\n[Other]\nOn=Yes\n";

    access_ini_read(text, sizeof(text) - 1, &s);

    EXPECT_EQ(s.sticky, 1);       // Sections and keys in any case.
    EXPECT_EQ(s.sticky_lock, 1);  // Not a yes or a no: the default stays.
    EXPECT_EQ(s.mouse_speed, 80u);
    EXPECT_EQ(s.serial_baud, 300u);
    EXPECT_EQ(s.serial_port, 1);
    EXPECT_EQ(s.timeout_minutes, 15u);
    EXPECT_EQ(s.mouse, 0);

    char small[16];

    EXPECT_EQ(access_ini_write(&s, small, sizeof(small)), 0u);
}

}  // namespace