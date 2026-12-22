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
 * @file calibration_tests.cpp
 * @brief Unit tests for the joysticks' calibration: axes spread on each side of their centre, dead zones, triggers,
 * and the calibrations kept for each kind of device.
 */

#include <gtest/gtest.h>

#include "dev/joystick_calibration.h"

namespace
{

dos64_joystick_axis_calibration axis(int32_t minimum, int32_t center, int32_t maximum, uint16_t dead_zone = 0)
{ return {minimum, center, maximum, dead_zone, 0}; }

dos64_joystick_calibration of(uint16_t vendor, uint16_t product, dos64_joystick_axis_calibration first)
{
    dos64_joystick_calibration c{};

    c.size    = sizeof(c);
    c.vendor  = vendor;
    c.product = product;
    c.axes[0] = first;
    return c;
}

bool set(joystick_calibrations &table, dos64_joystick_calibration c) { return joystick_calibrations_set(&table, &c); }

}  // namespace

TEST(JoystickCalibration, EightBitsCentredAt128)
{
    auto a = axis(0, 128, 255);

    EXPECT_EQ(joystick_calibrate(&a, 0), -32767);
    EXPECT_EQ(joystick_calibrate(&a, 128), 0);
    EXPECT_EQ(joystick_calibrate(&a, 255), 32767);
    EXPECT_EQ(joystick_calibrate(&a, 64), -16383);
    EXPECT_EQ(joystick_calibrate(&a, 300), 32767);  // Beyond what was calibrated.
}

TEST(JoystickCalibration, OffCentreStickSpreadsEachSide)
{
    // A worn stick at rest at 140, from 10 to 250.
    auto a = axis(10, 140, 250);

    EXPECT_EQ(joystick_calibrate(&a, 140), 0);
    EXPECT_EQ(joystick_calibrate(&a, 75), -16383);
    EXPECT_EQ(joystick_calibrate(&a, 195), 16383);
    EXPECT_EQ(joystick_calibrate(&a, 10), -32767);
}

TEST(JoystickCalibration, XboxSticksAndTriggers)
{
    auto stick   = axis(-32768, 0, 32767);
    auto trigger = axis(0, 0, 1023);

    EXPECT_EQ(joystick_calibrate(&stick, -32768), -32767);
    EXPECT_EQ(joystick_calibrate(&stick, 32767), 32767);
    EXPECT_EQ(joystick_calibrate(&trigger, 0), 0);
    EXPECT_EQ(joystick_calibrate(&trigger, 1023), 32767);
}

TEST(JoystickCalibration, DeadZone)
{
    auto a = axis(-32768, 0, 32767, 4096);

    EXPECT_EQ(joystick_calibrate(&a, 4000), 0);
    EXPECT_EQ(joystick_calibrate(&a, -4096), 0);
    EXPECT_EQ(joystick_calibrate(&a, 32767), 32767);
    EXPECT_EQ(joystick_calibrate(&a, -32768), -32767);

    // Halfway beyond the dead zone is half the range.
    EXPECT_NEAR(joystick_calibrate(&a, 4096 + (32767 - 4096) / 2), 16383, 1);
}

TEST(JoystickCalibration, UnusableIsZero)
{
    auto none = axis(0, 0, 0), outside = axis(0, 300, 255);

    EXPECT_FALSE(joystick_axis_usable(&none));
    EXPECT_FALSE(joystick_axis_usable(&outside));
    EXPECT_EQ(joystick_calibrate(&none, 12), 0);
}

TEST(JoystickCalibration, KeptByVendorAndProduct)
{
    joystick_calibrations           table{};
    dos64_joystick_axis_calibration defaults[DOS64_JOYSTICK_AXES], out[DOS64_JOYSTICK_AXES];

    for(auto &d : defaults) d = axis(0, 128, 255);

    ASSERT_TRUE(set(table, of(0x054C, 0x05C4, axis(10, 140, 250))));
    EXPECT_EQ(table.count, 1);

    // Its device takes the axis set, and the driver's for the others; another device keeps the driver's.
    joystick_calibrations_for(&table, 0x054C, 0x05C4, defaults, out);
    EXPECT_EQ(out[0].center, 140);
    EXPECT_EQ(out[1].center, 128);

    joystick_calibrations_for(&table, 0x045E, 0x028E, defaults, out);
    EXPECT_EQ(out[0].center, 128);

    // Set again: replaced, not added.
    ASSERT_TRUE(set(table, of(0x054C, 0x05C4, axis(0, 120, 255))));
    EXPECT_EQ(table.count, 1);
    joystick_calibrations_for(&table, 0x054C, 0x05C4, defaults, out);
    EXPECT_EQ(out[0].center, 120);

    // No usable axis: forgotten.
    ASSERT_TRUE(set(table, of(0x054C, 0x05C4, axis(0, 0, 0))));
    EXPECT_EQ(table.count, 0);
}

TEST(JoystickCalibration, TableFull)
{
    joystick_calibrations table{};

    for(uint16_t i = 0; i < DOS64_JOYSTICK_CALIBRATIONS; i++) ASSERT_TRUE(set(table, of(1, i, axis(0, 1, 2))));

    EXPECT_FALSE(set(table, of(2, 0, axis(0, 1, 2))));
    EXPECT_TRUE(set(table, of(1, 3, axis(0, 2, 4))));  // Replacing still works.
}