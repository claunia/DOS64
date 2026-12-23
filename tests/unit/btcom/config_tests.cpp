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
 * @file config_tests.cpp
 * @brief Unit tests for BTCOM.SYS's command line, from its own config.c: ports bound to devices and the server port,
 * /IDLE: and /Q, and each error.
 */

#include <gtest/gtest.h>
#include <cstring>

#include "config.h"

namespace
{

TEST(BtcomConfig, NothingIsAServerOnCom5)
{
    btcom_config c;

    ASSERT_TRUE(btcom_config_parse("", &c));
    ASSERT_EQ(c.count, 1);
    EXPECT_STREQ(c.ports[0].name, "COM5");
    EXPECT_TRUE(c.ports[0].server);
    EXPECT_EQ(c.idle, (unsigned)BTCOM_IDLE_DEFAULT);
    EXPECT_FALSE(c.quiet);
    ASSERT_TRUE(btcom_config_parse(nullptr, &c));
    EXPECT_EQ(c.count, 1);
}

TEST(BtcomConfig, PortsAndSwitches)
{
    btcom_config c;

    ASSERT_TRUE(btcom_config_parse("com6=00:11:22:aa:BB:cc,3  COM7=server/IDLE:60 /q COM8=01-02-03-04-05-06", &c));
    ASSERT_EQ(c.count, 3);
    EXPECT_STREQ(c.ports[0].name, "COM6");
    EXPECT_FALSE(c.ports[0].server);

    const uint8_t first[] = {0x00, 0x11, 0x22, 0xAA, 0xBB, 0xCC};

    EXPECT_EQ(0, memcmp(c.ports[0].address, first, 6));
    EXPECT_EQ(c.ports[0].channel, 3);
    EXPECT_STREQ(c.ports[1].name, "COM7");
    EXPECT_TRUE(c.ports[1].server);
    EXPECT_STREQ(c.ports[2].name, "COM8");
    EXPECT_EQ(c.ports[2].address[5], 0x06);
    EXPECT_EQ(c.ports[2].channel, 0);
    EXPECT_EQ(c.idle, 60u);
    EXPECT_TRUE(c.quiet);
}

TEST(BtcomConfig, Errors)
{
    const char *too_many = "COM2=SERVER COM3=01:02:03:04:05:06 COM4=01:02:03:04:05:07 COM5=01:02:03:04:05:08 "
                           "COM6=01:02:03:04:05:09";

    struct
    {
        const char *line;
        int         error;
        int         at;
    } cases[] = {
        {                       "COM1=SERVER",      BTCOM_CONFIG_NAME,  0},
        {                      "COM10=SERVER",      BTCOM_CONFIG_NAME,  0},
        {                       "LPT2=SERVER",      BTCOM_CONFIG_NAME,  0},
        {                              "COM5",    BTCOM_CONFIG_SYNTAX,  0},
        {               "COM5=00:11:22:33:44",   BTCOM_CONFIG_ADDRESS,  5},
        {            "COM5=00:11:22:33:44:5G",   BTCOM_CONFIG_ADDRESS,  5},
        {          "COM5=00:11:22:33:44:55;3",   BTCOM_CONFIG_ADDRESS,  5},
        {         "COM5=00:11:22:33:44:55,31",   BTCOM_CONFIG_CHANNEL, 23},
        {           "COM5=00:11:22:33:44:55,",   BTCOM_CONFIG_CHANNEL, 23},
        {"COM5=SERVER COM5=00:11:22:33:44:55", BTCOM_CONFIG_DUPLICATE, 12},
        {           "COM5=SERVER COM6=SERVER", BTCOM_CONFIG_DUPLICATE, 12},
        {      "COM2=SERVER COM3=1:2:3:4:5:6",   BTCOM_CONFIG_ADDRESS, 17},
        {                            too_many,  BTCOM_CONFIG_TOO_MANY, 81},
        {                           "/IDLE:0",      BTCOM_CONFIG_IDLE,  0},
        {                        "/IDLE:3601",      BTCOM_CONFIG_IDLE,  0},
        {                            "/IDLE:",    BTCOM_CONFIG_SYNTAX,  0},
        {                                "/X",    BTCOM_CONFIG_SYNTAX,  0},
    };

    for(const auto &t : cases)
    {
        btcom_config c;

        EXPECT_FALSE(btcom_config_parse(t.line, &c)) << t.line;
        EXPECT_EQ(c.error, t.error) << t.line;
        EXPECT_EQ(c.where - t.line, t.at) << t.line;
    }
}

}  // namespace