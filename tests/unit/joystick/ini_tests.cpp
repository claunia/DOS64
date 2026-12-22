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
 * @file ini_tests.cpp
 * @brief Unit tests for JOYSTICK.EXE's calibrations (apps/joystick/settings.c): JOYSTICK.INI read and written, and
 * axes calibrated from where they rested and how far they went.
 */

#include <cstring>
#include <string>

#include <gtest/gtest.h>

#include "joystick.h"

namespace
{

joystick_ini parse(const std::string &text)
{
    joystick_ini ini;

    joystick_ini_parse(text.data(), text.size(), &ini);
    return ini;
}

dos64_joystick_axis_calibration axis(int32_t minimum, int32_t center, int32_t maximum, uint16_t dead_zone = 0)
{ return {minimum, center, maximum, dead_zone, 0}; }

}  // namespace

TEST(JoystickIni, Parse)
{
    joystick_ini ini = parse("; Comment\r\n[054C:05C4]\r\nName=Wireless Controller\r\nAxis1=0,128,255,0\r\n"
                             "AXIS2 = 3, 126, 252\r\nAxis9=1,2,3\r\nAxis3=bad\r\n[Other]\r\nAxis1=1,2,3\r\n"
                             "[045e:028E]\r\nAxis5=0,0,255,10\r\n");

    ASSERT_EQ(ini.count, 2u);

    const joystick_ini_device &ds4 = ini.devices[0];

    EXPECT_EQ(ds4.calibration.vendor, 0x054C);
    EXPECT_EQ(ds4.calibration.product, 0x05C4);
    EXPECT_STREQ(ds4.name, "Wireless Controller");
    EXPECT_EQ(ds4.calibration.axes[0].center, 128);
    EXPECT_EQ(ds4.calibration.axes[1].minimum, 3);
    EXPECT_EQ(ds4.calibration.axes[1].maximum, 252);
    EXPECT_EQ(ds4.calibration.axes[2].maximum, 0);  // Not understood: left out.

    EXPECT_EQ(ini.devices[1].calibration.vendor, 0x045E);
    EXPECT_EQ(ini.devices[1].calibration.axes[4].dead_zone, 10);
}

TEST(JoystickIni, WriteReadsBack)
{
    joystick_ini               ini = parse("");
    dos64_joystick_calibration c{};

    c.vendor  = 0x046D;
    c.product = 0xC215;
    c.axes[0] = axis(0, 512, 1023, 100);
    c.axes[3] = axis(-32768, 0, 32767);
    ASSERT_TRUE(joystick_ini_set(&ini, &c, "Extreme 3D"));

    char   text[1024];
    size_t length = joystick_ini_write(&ini, text, sizeof(text));

    ASSERT_GT(length, 0u);

    std::string written(text, length);

    EXPECT_NE(written.find("[046D:C215]\r\nName=Extreme 3D\r\nAxis1=0,512,1023,100\r\nAxis4=-32768,0,32767,0\r\n"),
              std::string::npos);
    EXPECT_EQ(written.find("Axis2"), std::string::npos);

    joystick_ini again = parse(written);

    ASSERT_EQ(again.count, 1u);
    EXPECT_EQ(memcmp(&again.devices[0].calibration.axes, &c.axes, sizeof(c.axes)), 0);

    EXPECT_EQ(joystick_ini_write(&ini, text, 20), 0u);  // Too small.
}

TEST(JoystickIni, SetReplacesAndRemoveForgets)
{
    joystick_ini               ini = parse("[0001:0002]\r\nAxis1=0,1,2\r\n[0003:0004]\r\nAxis1=0,1,2\r\n");
    dos64_joystick_calibration c{};

    c.vendor  = 0x0001;
    c.product = 0x0002;
    c.axes[0] = axis(0, 5, 10);
    ASSERT_TRUE(joystick_ini_set(&ini, &c, "One"));
    EXPECT_EQ(ini.count, 2u);
    EXPECT_EQ(ini.devices[0].calibration.axes[0].center, 5);

    joystick_ini_remove(&ini, 0x0001, 0x0002);
    ASSERT_EQ(ini.count, 1u);
    EXPECT_EQ(ini.devices[0].calibration.vendor, 0x0003);
}

TEST(JoystickIni, ComputeStick)
{
    auto                            before = axis(0, 128, 255, 7);
    dos64_joystick_axis_calibration out;

    ASSERT_TRUE(joystick_compute_axis(131, 8, 247, &before, &out));
    EXPECT_EQ(out.minimum, 8);
    EXPECT_EQ(out.center, 131);
    EXPECT_EQ(out.maximum, 247);
    EXPECT_EQ(out.dead_zone, 7);
}

TEST(JoystickIni, ComputeTrigger)
{
    auto                            before = axis(0, 512, 1023);
    dos64_joystick_axis_calibration out;

    // At rest a few counts above its least: a trigger, centred there.
    ASSERT_TRUE(joystick_compute_axis(6, 2, 1020, &before, &out));
    EXPECT_EQ(out.center, 2);

    // One at rest at its most, as some gamepads report theirs.
    ASSERT_TRUE(joystick_compute_axis(1019, 0, 1023, &before, &out));
    EXPECT_EQ(out.center, 1023);
}

TEST(JoystickIni, ComputeLeftAlone)
{
    auto                            before = axis(-32768, 0, 32767);
    dos64_joystick_axis_calibration out;

    EXPECT_FALSE(joystick_compute_axis(10, -300, 400, &before, &out));
    EXPECT_EQ(out.maximum, 0);
}