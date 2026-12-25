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
 * @file sonypad_tests.cpp
 * @brief Unit tests for Sony's pads over Bluetooth (drivers/bluetooth/sonypad.c): the models told apart, the short
 * report and both full reports decoded alike, CRCs checked, and the output report built.
 *
 * The CRCs expected were computed with zlib's crc32, which is the same CRC-32.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "sonypad.h"

namespace
{

/// Puts the full report's CRC, of the HIDP header @p seed and its first 74 bytes, at its end.
void seal(std::vector<uint8_t> &report, uint8_t seed)
{
    uint32_t crc = sonypad_crc32(seed, report.data(), 74);

    for(int i = 0; i < 4; i++) report[74 + i] = (uint8_t)(crc >> (8 * i));
}

/// The state both short and DualShock 4 full reports carry in this test: sticks, the hat right, Cross, Triangle, L1,
/// Options and PS, the triggers.
const uint8_t state[9] = {0x10, 0x80, 0xF0, 0x7F, 0xA2, 0x21, 0x15, 0x40, 0xFF};

void expect_state(const sonypad_state &s)
{
    EXPECT_EQ(s.axes[0], 0x10);
    EXPECT_EQ(s.axes[1], 0x80);
    EXPECT_EQ(s.axes[2], 0xF0);
    EXPECT_EQ(s.axes[3], 0x7F);
    EXPECT_EQ(s.axes[4], 0x40);
    EXPECT_EQ(s.axes[5], 0xFF);
    EXPECT_EQ(s.hat, 2);
    // Cross (2), Triangle (4), L1 (5), Options (10), PS (13).
    EXPECT_EQ(s.buttons, 0x121Au);
}

}  // namespace

TEST(BluetoothSonyPad, Models)
{
    EXPECT_EQ(sonypad_model(0x054C, 0x0CE6), SONYPAD_DUALSENSE);
    EXPECT_EQ(sonypad_model(0x054C, 0x0DF2), SONYPAD_DUALSENSE);
    EXPECT_EQ(sonypad_model(0x054C, 0x05C4), SONYPAD_DUALSHOCK4);
    EXPECT_EQ(sonypad_model(0x054C, 0x09CC), SONYPAD_DUALSHOCK4);
    EXPECT_EQ(sonypad_model(0x054C, 0x0268), SONYPAD_NONE);
    EXPECT_EQ(sonypad_model(0x045E, 0x0CE6), SONYPAD_NONE);
    EXPECT_EQ(sonypad_buttons(SONYPAD_DUALSENSE), 15);
    EXPECT_EQ(sonypad_buttons(SONYPAD_DUALSHOCK4), 14);
    EXPECT_EQ(sonypad_feature(SONYPAD_DUALSENSE), 0x05);
    EXPECT_EQ(sonypad_feature(SONYPAD_DUALSHOCK4), 0x02);
}

TEST(BluetoothSonyPad, Crc)
{
    const uint8_t digits[]  = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    const uint8_t zeros[73] = {0};

    EXPECT_EQ(sonypad_crc32(0xA2, digits, sizeof(digits)), 0x63DA9F12u);
    EXPECT_EQ(sonypad_crc32(0xA1, zeros, sizeof(zeros)), 0x8CD3CE82u);
}

TEST(BluetoothSonyPad, ShortReport)
{
    std::vector<uint8_t> report = {0x01};
    sonypad_state        s;
    bool                 full = true;

    report.insert(report.end(), state, state + sizeof(state));

    for(uint8_t model : {SONYPAD_DUALSENSE, SONYPAD_DUALSHOCK4})
    {
        ASSERT_TRUE(sonypad_decode(model, report.data(), report.size(), &s, &full));
        EXPECT_FALSE(full);
        expect_state(s);
    }

    // Too short, or no pad.
    EXPECT_FALSE(sonypad_decode(SONYPAD_DUALSENSE, report.data(), 9, &s, nullptr));
    EXPECT_FALSE(sonypad_decode(SONYPAD_NONE, report.data(), report.size(), &s, nullptr));

    // The hat at rest.
    report[5] = 0x08;
    ASSERT_TRUE(sonypad_decode(SONYPAD_DUALSENSE, report.data(), report.size(), &s, nullptr));
    EXPECT_EQ(s.hat, 0xFF);
}

TEST(BluetoothSonyPad, DualShock4FullReport)
{
    std::vector<uint8_t> report(SONYPAD_FULL_LENGTH, 0);
    sonypad_state        s;
    bool                 full = false;

    report[0] = 0x11;
    report[1] = 0xC0;
    std::memcpy(&report[3], state, sizeof(state));
    seal(report, 0xA1);

    ASSERT_TRUE(sonypad_decode(SONYPAD_DUALSHOCK4, report.data(), report.size(), &s, &full));
    EXPECT_TRUE(full);
    expect_state(s);

    // Not a DualSense's report; and a CRC that does not match is refused.
    EXPECT_FALSE(sonypad_decode(SONYPAD_DUALSENSE, report.data(), report.size(), &s, nullptr));
    report[10] ^= 1;
    EXPECT_FALSE(sonypad_decode(SONYPAD_DUALSHOCK4, report.data(), report.size(), &s, nullptr));
}

TEST(BluetoothSonyPad, DualSenseFullReport)
{
    std::vector<uint8_t> report(SONYPAD_FULL_LENGTH, 0);
    sonypad_state        s;
    bool                 full = false;

    // As USB's report 1 after its ID: the sticks, the triggers, a counter, the hat at rest with Square, R3, then the
    // touch pad's button and mute.
    const uint8_t usb[10] = {0x00, 0xFF, 0x81, 0x7E, 0x20, 0x30, 0x55, 0x18, 0x80, 0x06};

    report[0] = 0x31;
    report[1] = 0x10;
    std::memcpy(&report[2], usb, sizeof(usb));
    seal(report, 0xA1);

    ASSERT_TRUE(sonypad_decode(SONYPAD_DUALSENSE, report.data(), report.size(), &s, &full));
    EXPECT_TRUE(full);
    EXPECT_EQ(s.axes[0], 0x00);
    EXPECT_EQ(s.axes[1], 0xFF);
    EXPECT_EQ(s.axes[2], 0x81);
    EXPECT_EQ(s.axes[3], 0x7E);
    EXPECT_EQ(s.axes[4], 0x20);
    EXPECT_EQ(s.axes[5], 0x30);
    EXPECT_EQ(s.hat, 0xFF);
    // Square (1), R3 (12), the touch pad (14), mute (15).
    EXPECT_EQ(s.buttons, 0x6801u);

    EXPECT_FALSE(sonypad_decode(SONYPAD_DUALSENSE, report.data(), report.size() - 1, &s, nullptr));
    report[77] ^= 0x80;
    EXPECT_FALSE(sonypad_decode(SONYPAD_DUALSENSE, report.data(), report.size(), &s, nullptr));
}

TEST(BluetoothSonyPad, DualShock4Battery)
{
    std::vector<uint8_t> report(SONYPAD_FULL_LENGTH, 0);
    sonypad_state        s;

    // Its status at 29 after the pad's state starts: the level in tens, 10h when a cable charges it.
    const struct
    {
        uint8_t status, battery;
    } cases[] = {
        {0x00,                  5},
        {0x07,                 75},
        {0x09,                 95},
        {0x0A,                100},
        {0x13,                 35},
        {0x1A,                100},
        {0x1B,                100},
        {0x1F, SONYPAD_NO_BATTERY}
    };

    report[0] = 0x11;
    report[1] = 0xC0;

    for(const auto &c : cases)
    {
        report[3 + 29] = c.status;
        seal(report, 0xA1);
        ASSERT_TRUE(sonypad_decode(SONYPAD_DUALSHOCK4, report.data(), report.size(), &s, nullptr));
        EXPECT_EQ(s.battery, c.battery) << "status " << (int)c.status;
    }

    // The short report tells none.
    const uint8_t short_report[10] = {0x01, 0x80, 0x80, 0x80, 0x80, 0x08};

    ASSERT_TRUE(sonypad_decode(SONYPAD_DUALSHOCK4, short_report, sizeof(short_report), &s, nullptr));
    EXPECT_EQ(s.battery, SONYPAD_NO_BATTERY);
}

TEST(BluetoothSonyPad, DualSenseBattery)
{
    std::vector<uint8_t> report(SONYPAD_FULL_LENGTH, 0);
    sonypad_state        s;

    // Its status at 52 after the pad's state starts: the level in tens below, the charge's state above.
    const struct
    {
        uint8_t status, battery;
    } cases[] = {
        {0x00,                  5},
        {0x04,                 45},
        {0x0A,                100},
        {0x16,                 65},
        {0x20,                100},
        {0xA0, SONYPAD_NO_BATTERY},
        {0xF5, SONYPAD_NO_BATTERY}
    };

    report[0] = 0x31;
    report[1] = 0x10;

    for(const auto &c : cases)
    {
        report[2 + 52] = c.status;
        seal(report, 0xA1);
        ASSERT_TRUE(sonypad_decode(SONYPAD_DUALSENSE, report.data(), report.size(), &s, nullptr));
        EXPECT_EQ(s.battery, c.battery) << "status " << (int)c.status;
    }
}

TEST(BluetoothSonyPad, OutputReports)
{
    uint8_t out[SONYPAD_FULL_LENGTH + 2];

    ASSERT_EQ(sonypad_output(SONYPAD_DUALSENSE, 3, 0x04, 0x00, 0x00, 0x40, out, sizeof(out)),
              (size_t)SONYPAD_FULL_LENGTH);
    EXPECT_EQ(out[0], 0x31);
    EXPECT_EQ(out[1], 0x30);
    EXPECT_EQ(out[2], 0x10);
    EXPECT_EQ(out[3 + 1], 0x14);   // The light bar's and the player's LEDs' flags.
    EXPECT_EQ(out[3 + 38], 0x02);  // The light bar's set-up...
    EXPECT_EQ(out[3 + 41], 0x02);  // ...turning the blue light out.
    EXPECT_EQ(out[3 + 43], 0x04);
    EXPECT_EQ(out[3 + 46], 0x40);

    uint32_t crc = sonypad_crc32(0xA2, out, 74);

    EXPECT_EQ(out[74] | out[75] << 8 | out[76] << 16 | (uint32_t)out[77] << 24, crc);

    ASSERT_EQ(sonypad_output(SONYPAD_DUALSHOCK4, 0, 0, 0x10, 0x20, 0x30, out, sizeof(out)),
              (size_t)SONYPAD_FULL_LENGTH);
    EXPECT_EQ(out[0], 0x11);
    EXPECT_EQ(out[1], 0xC0);
    EXPECT_EQ(out[3], 0x02);
    EXPECT_EQ(out[8], 0x10);
    EXPECT_EQ(out[10], 0x30);
    EXPECT_EQ(out[74] | out[75] << 8 | out[76] << 16 | (uint32_t)out[77] << 24, sonypad_crc32(0xA2, out, 74));

    EXPECT_EQ(sonypad_output(SONYPAD_DUALSENSE, 0, 0, 0, 0, 0, out, 10), 0u);
    EXPECT_EQ(sonypad_output(SONYPAD_NONE, 0, 0, 0, 0, 0, out, sizeof(out)), 0u);
}