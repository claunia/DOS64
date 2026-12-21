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
 * @file usb_tests.cpp
 * @brief Unit tests for lib/usb's configuration descriptor walk.
 */

#include <gtest/gtest.h>

#include <usb/usb.h>

TEST(UsbDescriptors, Interfaces)
{
    // A configuration with a boot keyboard (HID descriptor, interrupt IN) and a mass storage interface (bulk IN and
    // OUT, an alternate setting that is skipped, a SuperSpeed companion).
    const uint8_t config[] = {
        9, 2,    70,   0,    2, 1, 0,    0x80, 50,  // Configuration.
        9, 4,    0,    0,    1, 3, 1,    1,    0,   // Interface 0: HID, boot, keyboard.
        9, 0x21, 0x11, 0x01, 0, 1, 0x22, 63,   0,   // HID: report descriptor of 63 bytes.
        7, 5,    0x81, 3,    8, 0, 10,              // Interrupt IN 1, 8 bytes, every 10.
        9, 4,    1,    0,    2, 8, 6,    0x50, 0,   // Interface 1: storage, SCSI, BOT.
        7, 5,    0x82, 2,    0, 2, 0,               // Bulk IN 2, 512 bytes.
        6, 0x30, 4,    0,    0, 0,                  // Companion: burst 4.
        7, 5,    0x02, 2,    0, 2, 0,               // Bulk OUT 2.
        9, 4,    1,    1,    0, 8, 6,    0x62, 0,   // Alternate setting 1 of interface 1.
    };
    usb_interface i;

    ASSERT_TRUE(usb_config_interface(config, sizeof(config), 0, &i));
    EXPECT_EQ(i.interface_class, 3);
    EXPECT_EQ(i.protocol, 1);
    EXPECT_EQ(i.report_length, 63);
    ASSERT_EQ(i.endpoint_count, 1);
    EXPECT_EQ(i.endpoints[0].address, 0x81);
    EXPECT_EQ(i.endpoints[0].type, USB_ENDPOINT_INTERRUPT);
    EXPECT_EQ(i.endpoints[0].interval, 10);

    ASSERT_TRUE(usb_config_interface(config, sizeof(config), 1, &i));
    EXPECT_EQ(i.interface_class, 8);
    EXPECT_EQ(i.protocol, 0x50);
    ASSERT_EQ(i.endpoint_count, 2);
    EXPECT_EQ(i.endpoints[0].max_packet, 512);
    EXPECT_EQ(i.endpoints[0].max_burst, 4);
    EXPECT_EQ(i.endpoints[1].address, 0x02);

    EXPECT_FALSE(usb_config_interface(config, sizeof(config), 2, &i));
}

TEST(UsbDescriptors, AlternateSettingsAndPipes)
{
    // A UAS disk on USB 3: Bulk-Only in setting 0, UAS in setting 1 with its four pipes, the status and data ones with
    // 2^5 streams, each named by its pipe usage descriptor.
    const uint8_t config[] = {
        9, 2,    121,  0, 1, 1, 0, 0x80, 50,  // Configuration.
        9, 4,    0,    0, 2, 8, 6, 0x50, 0,   // Interface 0, setting 0: BOT.
        7, 5,    0x81, 2, 0, 4, 0,            // Bulk IN 1.
        6, 0x30, 15,   0, 0, 0,               // Companion: burst 15.
        7, 5,    0x02, 2, 0, 4, 0,            // Bulk OUT 2.
        6, 0x30, 15,   0, 0, 0,               //
        9, 4,    0,    1, 4, 8, 6, 0x62, 0,   // Interface 0, setting 1: UAS.
        7, 5,    0x01, 2, 0, 4, 0,            // Bulk OUT 1: command.
        6, 0x30, 0,    0, 0, 0,               //
        4, 0x24, 1,    0,                     // Pipe usage: command.
        7, 5,    0x82, 2, 0, 4, 0,            // Bulk IN 2: status.
        6, 0x30, 0,    5, 0, 0,               // 32 streams.
        4, 0x24, 2,    0,                     //
        7, 5,    0x83, 2, 0, 4, 0,            // Bulk IN 3: data in.
        6, 0x30, 15,   5, 0, 0,               //
        4, 0x24, 3,    0,                     //
        7, 5,    0x04, 2, 0, 4, 0,            // Bulk OUT 4: data out.
        6, 0x30, 15,   5, 0, 0,               //
        4, 0x24, 4,    0,                     //
    };
    usb_interface i;

    ASSERT_TRUE(usb_config_setting(config, sizeof(config), 0, 0, &i));
    EXPECT_EQ(i.protocol, 0x50);
    ASSERT_EQ(i.endpoint_count, 2);
    EXPECT_EQ(i.endpoints[0].pipe, 0);
    EXPECT_EQ(i.endpoints[0].max_streams, 0);

    ASSERT_TRUE(usb_config_setting(config, sizeof(config), 0, 1, &i));
    EXPECT_EQ(i.alternate, 1);
    EXPECT_EQ(i.protocol, 0x62);
    ASSERT_EQ(i.endpoint_count, 4);
    EXPECT_EQ(i.endpoints[0].address, 0x01);
    EXPECT_EQ(i.endpoints[0].pipe, 1);
    EXPECT_EQ(i.endpoints[0].max_streams, 0);
    EXPECT_EQ(i.endpoints[1].pipe, 2);
    EXPECT_EQ(i.endpoints[1].max_streams, 5);
    EXPECT_EQ(i.endpoints[2].pipe, 3);
    EXPECT_EQ(i.endpoints[2].max_burst, 15);
    EXPECT_EQ(i.endpoints[3].address, 0x04);
    EXPECT_EQ(i.endpoints[3].pipe, 4);

    EXPECT_FALSE(usb_config_setting(config, sizeof(config), 0, 2, &i));
    EXPECT_FALSE(usb_config_setting(config, sizeof(config), 1, 0, &i));

    // Only setting 0 is counted by index.
    ASSERT_TRUE(usb_config_interface(config, sizeof(config), 0, &i));
    EXPECT_EQ(i.protocol, 0x50);
    EXPECT_FALSE(usb_config_interface(config, sizeof(config), 1, &i));
}