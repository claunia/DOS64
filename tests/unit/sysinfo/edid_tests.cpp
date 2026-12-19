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
 * @file edid_tests.cpp
 * @brief Tests of SYSINFO's reading of a display's EDID.
 */

#include <gtest/gtest.h>

#include <cstring>

#include "edid.h"

namespace
{
/** An EDID 1.4 base block, made by hand: "DEL", a 1920x1080 preferred mode at 148.5 MHz, a name and a serial. */
void sample(uint8_t e[128])
{
    std::memset(e, 0, 128);

    const uint8_t header[8] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};

    std::memcpy(e, header, 8);

    // D, E, L: 4, 5, 12 in five bits each.
    unsigned id = 4u << 10 | 5u << 5 | 12u;

    e[8]  = (uint8_t)(id >> 8);
    e[9]  = (uint8_t)id;
    e[10] = 0x34, e[11] = 0x12;                              // Product 1234h.
    e[12] = 0x78, e[13] = 0x56, e[14] = 0x34, e[15] = 0x12;  // Serial 12345678h.
    e[16] = 10, e[17] = 30;                                  // Week 10 of 2020.
    e[18] = 1, e[19] = 4;
    e[20] = 0x80;  // Digital.
    e[21] = 53, e[22] = 30;

    // 1920x1080, 148.5 MHz, blanking 280 and 45: 60 Hz.
    uint8_t *t = &e[54];

    t[0] = 0x02, t[1] = 0x3A;  // 14850 x 10 kHz.
    t[2] = 0x80, t[3] = 0x18, t[4] = 0x71;
    t[5] = 0x38, t[6] = 0x2D, t[7] = 0x40;

    uint8_t *name = &e[72];

    name[3] = 0xFC;
    std::memcpy(&name[5], "DELL P2419H\n ", 13);

    uint8_t *serial = &e[90];

    serial[3] = 0xFF;
    std::memcpy(&serial[5], "ABC123      ", 13);

    e[108 + 3] = 0x10;  // A dummy descriptor.
    e[126]     = 1;

    uint8_t sum = 0;

    for(int i = 0; i < 127; i++) sum = (uint8_t)(sum + e[i]);

    e[127] = (uint8_t)(0x100 - sum);
}
}  // namespace

TEST(Edid, BaseBlock)
{
    uint8_t   e[128];
    edid_info info;

    sample(e);
    ASSERT_TRUE(edid_parse(e, sizeof(e), &info));
    EXPECT_TRUE(info.checksum_ok);
    EXPECT_STREQ(info.maker, "DEL");
    EXPECT_EQ(info.product, 0x1234);
    EXPECT_EQ(info.serial, 0x12345678u);
    EXPECT_EQ(info.week, 10u);
    EXPECT_EQ(info.year, 2020u);
    EXPECT_FALSE(info.model_year);
    EXPECT_EQ(info.version, 1u);
    EXPECT_EQ(info.revision, 4u);
    EXPECT_TRUE(info.digital);
    EXPECT_EQ(info.width_cm, 53u);
    EXPECT_EQ(info.height_cm, 30u);
    EXPECT_STREQ(info.name, "DELL P2419H");
    EXPECT_STREQ(info.serial_text, "ABC123");
    EXPECT_EQ(info.width, 1920u);
    EXPECT_EQ(info.height, 1080u);
    EXPECT_EQ(info.clock_khz, 148500u);
    EXPECT_EQ(info.refresh_centihz, 6000u);
    EXPECT_EQ(info.extensions, 1u);
}

TEST(Edid, NotOne)
{
    uint8_t   e[128];
    edid_info info;

    sample(e);
    EXPECT_FALSE(edid_parse(e, 64, &info));

    e[127] ^= 1;
    ASSERT_TRUE(edid_parse(e, sizeof(e), &info));
    EXPECT_FALSE(info.checksum_ok);

    e[0] = 1;
    EXPECT_FALSE(edid_parse(e, sizeof(e), &info));
}