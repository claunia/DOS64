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
 * @file avrcp_tests.cpp
 * @brief Unit tests for BTAUDIO.SYS's AVRCP absolute volume, from its own avrcp.c, against AVRCP 1.6's examples.
 */

#include <gtest/gtest.h>

#include <vector>

#include "avrcp.h"

namespace
{

std::vector<uint8_t> bytes(const uint8_t *data, size_t length) { return std::vector<uint8_t>(data, data + length); }

TEST(Avrcp, Commands)
{
    uint8_t out[32];

    // 25.16: Set Absolute Volume, CONTROL, panel, vendor dependent, the SIG's company, PDU 50h, one parameter.
    ASSERT_EQ(avrcp_set_absolute_volume(out, sizeof(out), 4, 0x40), 14u);
    EXPECT_EQ(bytes(out, 14), (std::vector<uint8_t>{0x40, 0x11, 0x0E, 0x00, 0x48, 0x00, 0x00, 0x19, 0x58, 0x50, 0x00,
                                                    0x00, 0x01, 0x40}));
    ASSERT_EQ(avrcp_set_absolute_volume(out, sizeof(out), 4, 0xFF), 14u);
    EXPECT_EQ(out[13], 0x7F);  // Bit 7 is reserved.
    EXPECT_EQ(avrcp_set_absolute_volume(out, 13, 4, 0x40), 0u);

    // 25.17: Register Notification of EVENT_VOLUME_CHANGED, NOTIFY, five parameters.
    ASSERT_EQ(avrcp_register_volume_changed(out, sizeof(out), 5), 18u);
    EXPECT_EQ(bytes(out, 18), (std::vector<uint8_t>{0x50, 0x11, 0x0E, 0x03, 0x48, 0x00, 0x00, 0x19, 0x58, 0x31, 0x00,
                                                    0x00, 0x05, 0x0D, 0x00, 0x00, 0x00, 0x00}));

    // 6.4.1: GetCapabilities of the events supported, STATUS.
    ASSERT_EQ(avrcp_get_events(out, sizeof(out), 6), 14u);
    EXPECT_EQ(bytes(out, 14), (std::vector<uint8_t>{0x60, 0x11, 0x0E, 0x01, 0x48, 0x00, 0x00, 0x19, 0x58, 0x10, 0x00,
                                                    0x00, 0x01, 0x03}));
}

TEST(Avrcp, Answers)
{
    avrcp_message message;
    uint8_t       volume = 0;

    // Set Absolute Volume accepted at 3Fh (the headphones' own step).
    const uint8_t accepted[] = {0x42, 0x11, 0x0E, 0x09, 0x48, 0x00, 0x00, 0x19, 0x58, 0x50, 0x00, 0x00, 0x01, 0x3F};

    ASSERT_TRUE(avrcp_parse(accepted, sizeof(accepted), &message));
    EXPECT_EQ(message.label, 4);
    EXPECT_TRUE(message.response);
    EXPECT_EQ(message.ctype, AVRCP_ACCEPTED);
    EXPECT_EQ(message.pdu, AVRCP_SET_ABSOLUTE_VOLUME);
    ASSERT_TRUE(avrcp_volume(&message, &volume));
    EXPECT_EQ(volume, 0x3F);

    // The notification's interim answer, then a change made on the headphones.
    const uint8_t interim[] = {0x52, 0x11, 0x0E, 0x0F, 0x48, 0x00, 0x00, 0x19,
                               0x58, 0x31, 0x00, 0x00, 0x02, 0x0D, 0x20};
    const uint8_t changed[] = {0x52, 0x11, 0x0E, 0x0D, 0x48, 0x00, 0x00, 0x19,
                               0x58, 0x31, 0x00, 0x00, 0x02, 0x0D, 0x7F};

    ASSERT_TRUE(avrcp_parse(interim, sizeof(interim), &message));
    ASSERT_TRUE(avrcp_volume(&message, &volume));
    EXPECT_EQ(volume, 0x20);
    ASSERT_TRUE(avrcp_parse(changed, sizeof(changed), &message));
    ASSERT_TRUE(avrcp_volume(&message, &volume));
    EXPECT_EQ(volume, 0x7F);

    // Rejected: no volume.
    const uint8_t rejected[] = {0x52, 0x11, 0x0E, 0x0A, 0x48, 0x00, 0x00, 0x19, 0x58, 0x31, 0x00, 0x00, 0x01, 0x01};

    ASSERT_TRUE(avrcp_parse(rejected, sizeof(rejected), &message));
    EXPECT_FALSE(avrcp_volume(&message, &volume));

    // The events a target supports: playback status, track changed, volume changed.
    const uint8_t events[] = {0x62, 0x11, 0x0E, 0x0C, 0x48, 0x00, 0x00, 0x19, 0x58,
                              0x10, 0x00, 0x00, 0x05, 0x03, 0x03, 0x01, 0x02, 0x0D};

    ASSERT_TRUE(avrcp_parse(events, sizeof(events), &message));
    EXPECT_TRUE(avrcp_supports_volume(&message));
    EXPECT_FALSE(avrcp_parse(events, sizeof(events) - 1, &message));  // Shorter than its parameters say.

    std::vector<uint8_t> without(events, events + sizeof(events));

    without[17] = 0x05;
    ASSERT_TRUE(avrcp_parse(without.data(), without.size(), &message));
    EXPECT_FALSE(avrcp_supports_volume(&message));

    // Not AVRCP: short, another profile, another company, fragmented.
    std::vector<uint8_t> bad(accepted, accepted + sizeof(accepted));

    EXPECT_FALSE(avrcp_parse(bad.data(), 12, &message));
    bad[2] = 0x0C;
    EXPECT_FALSE(avrcp_parse(bad.data(), bad.size(), &message));
    bad[2] = 0x0E;
    bad[7] = 0x18;
    EXPECT_FALSE(avrcp_parse(bad.data(), bad.size(), &message));
    bad[7]  = 0x19;
    bad[10] = 0x01;
    EXPECT_FALSE(avrcp_parse(bad.data(), bad.size(), &message));
}

TEST(Avrcp, NotImplemented)
{
    uint8_t out[32];

    // A headphones' GetCapabilities to its source: echoed as a response, NOT IMPLEMENTED.
    const uint8_t command[] = {0x30, 0x11, 0x0E, 0x01, 0x48, 0x00, 0x00, 0x19, 0x58, 0x10, 0x00, 0x00, 0x01, 0x03};

    ASSERT_EQ(avrcp_not_implemented(command, sizeof(command), out, sizeof(out)), sizeof(command));
    EXPECT_EQ(out[0], 0x32);
    EXPECT_EQ(out[3], AVRCP_NOT_IMPLEMENTED);
    EXPECT_EQ(bytes(out + 4, sizeof(command) - 4), bytes(command + 4, sizeof(command) - 4));

    // Another profile's identifier: the IPID bit, nothing more.
    const uint8_t other[] = {0x30, 0x11, 0x0F, 0x01};

    ASSERT_EQ(avrcp_not_implemented(other, sizeof(other), out, sizeof(out)), 3u);
    EXPECT_EQ(bytes(out, 3), (std::vector<uint8_t>{0x33, 0x11, 0x0F}));

    // A response is not answered.
    EXPECT_EQ(avrcp_not_implemented(out, 3, out, sizeof(out)), 0u);
}

TEST(Avrcp, ButtonPressIsAcceptedAndOneKey)
{
    // A Razer Kraken Kitty V2 BT's button, captured: PASS THROUGH PLAY pressed, then released.
    const uint8_t press[]   = {0x30, 0x11, 0x0E, 0x00, 0x48, 0x7C, 0x44, 0x00};
    const uint8_t release[] = {0x40, 0x11, 0x0E, 0x00, 0x48, 0x7C, 0xC4, 0x00};
    avrcp_button  button    = {};
    uint8_t       out[32];
    size_t        n;

    EXPECT_TRUE(avrcp_button_command(&button, press, sizeof(press), 1000, out, sizeof(out), &n));
    ASSERT_EQ(n, sizeof(press));
    EXPECT_EQ(bytes(out, n), (std::vector<uint8_t>{0x32, 0x11, 0x0E, 0x09, 0x48, 0x7C, 0x44, 0x00}));

    EXPECT_FALSE(avrcp_button_command(&button, release, sizeof(release), 1200, out, sizeof(out), &n));
    ASSERT_EQ(n, sizeof(release));
    EXPECT_EQ(bytes(out, n), (std::vector<uint8_t>{0x42, 0x11, 0x0E, 0x09, 0x48, 0x7C, 0xC4, 0x00}));

    // The next press is a key again, PAUSE as PLAY.
    const uint8_t pause[] = {0x50, 0x11, 0x0E, 0x00, 0x48, 0x7C, 0x46, 0x00};

    EXPECT_TRUE(avrcp_button_command(&button, pause, sizeof(pause), 3000, out, sizeof(out), &n));
    EXPECT_EQ(out[3], AVRCP_ACCEPTED);
}

TEST(Avrcp, ButtonHeldIsOneKey)
{
    const uint8_t press[] = {0x30, 0x11, 0x0E, 0x00, 0x48, 0x7C, 0x44, 0x00};
    avrcp_button  button  = {};
    uint8_t       out[32];
    size_t        n;

    // Pressed again while held: answered, no second key.
    EXPECT_TRUE(avrcp_button_command(&button, press, sizeof(press), 1000, out, sizeof(out), &n));
    EXPECT_FALSE(avrcp_button_command(&button, press, sizeof(press), 2000, out, sizeof(out), &n));
    EXPECT_EQ(n, sizeof(press));
    EXPECT_FALSE(avrcp_button_command(&button, press, sizeof(press), 3500, out, sizeof(out), &n));

    // A release never heard: a press long after is a new one.
    EXPECT_TRUE(
        avrcp_button_command(&button, press, sizeof(press), 3500 + AVRCP_BUTTON_REPEAT_MS, out, sizeof(out), &n));
}

TEST(Avrcp, OtherCommandsAreNotTheButton)
{
    avrcp_button button = {};
    uint8_t      out[32];
    size_t       n = 99;

    // STOP, a vendor dependent command, a response and another profile's PLAY: left to NOT IMPLEMENTED.
    const uint8_t stop[]     = {0x30, 0x11, 0x0E, 0x00, 0x48, 0x7C, 0x45, 0x00};
    const uint8_t vendor[]   = {0x30, 0x11, 0x0E, 0x01, 0x48, 0x00, 0x00, 0x19, 0x58, 0x10, 0x00, 0x00, 0x01, 0x03};
    const uint8_t response[] = {0x32, 0x11, 0x0E, 0x09, 0x48, 0x7C, 0x44, 0x00};
    const uint8_t other[]    = {0x30, 0x11, 0x0F, 0x00, 0x48, 0x7C, 0x44, 0x00};

    for(auto *command : {stop, vendor, response, other})
    {
        size_t length = command == vendor ? sizeof(vendor) : sizeof(stop);

        EXPECT_FALSE(avrcp_button_command(&button, command, length, 1000, out, sizeof(out), &n));
        EXPECT_EQ(n, 0u);
    }

    EXPECT_EQ(avrcp_not_implemented(stop, sizeof(stop), out, sizeof(out)), sizeof(stop));
    EXPECT_EQ(out[3], AVRCP_NOT_IMPLEMENTED);
}

TEST(Avrcp, VolumeScales)
{
    EXPECT_EQ(avrcp_volume_of_percent(0), 0);
    EXPECT_EQ(avrcp_volume_of_percent(50), 64);
    EXPECT_EQ(avrcp_volume_of_percent(100), 127);
    EXPECT_EQ(avrcp_volume_of_percent(250), 127);
    EXPECT_EQ(avrcp_percent_of_volume(0), 0u);
    EXPECT_EQ(avrcp_percent_of_volume(64), 50u);
    EXPECT_EQ(avrcp_percent_of_volume(127), 100u);

    for(unsigned p = 0; p <= 100; p++) EXPECT_EQ(avrcp_percent_of_volume(avrcp_volume_of_percent(p)), p);
}

}  // namespace