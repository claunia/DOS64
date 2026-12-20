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
 * @file installhw_tests.cpp
 * @brief Tests of INSTALLHW's handling of CONFIG.SYS's DEVICE lines.
 */

extern "C"
{
#include "installhw.h"
}

#include <gtest/gtest.h>
#include <string>

TEST(InstallhwConfig, FindsTheDeviceLines)
{
    std::string   text = "FILES=40\r\nDEVICE=C:\\DOS64\\HDA.SYS /Q\r\nREM DEVICE=X.SYS\r\ndevicehigh ?= /L:1 "
                         "c:\\dos64\\ne2000.sys /IO:300\r\nDEVICE=ANSI.SYS\r\n";
    config_device d[8];
    unsigned      n = config_devices(text.data(), text.size(), d, 8);

    ASSERT_EQ(n, 3u);
    EXPECT_STREQ(d[0].driver, "HDA.SYS");
    EXPECT_EQ(d[0].line, 1u);
    EXPECT_FALSE(d[0].manual);
    EXPECT_STREQ(d[1].driver, "NE2000.SYS");
    EXPECT_EQ(d[1].line, 3u);
    EXPECT_TRUE(d[1].manual);  // An ISA card, by its port.
    EXPECT_STREQ(d[2].driver, "ANSI.SYS");
}

TEST(InstallhwConfig, RemovesALine)
{
    std::string text = "A\r\nB\r\nC";
    char        out[64];
    size_t      n;

    ASSERT_TRUE(config_remove_line(text.data(), text.size(), 1, out, sizeof(out), &n));
    EXPECT_EQ(std::string(out, n), "A\r\nC");
    ASSERT_TRUE(config_remove_line("A\r\n", 3, 0, out, sizeof(out), &n));
    EXPECT_EQ(n, 0u);
}

TEST(InstallhwConfig, AddsAtTheEndOrInACommonBlock)
{
    char   out[256];
    size_t n;

    ASSERT_TRUE(config_add_line("FILES=40", 8, "DEVICE=C:\\DOS64\\HDA.SYS", out, sizeof(out), &n));
    EXPECT_EQ(std::string(out, n), "FILES=40\r\nDEVICE=C:\\DOS64\\HDA.SYS\r\n");

    std::string menu = "[MENU]\r\nMENUITEM=A\r\n[A]\r\nFILES=40\r\n";

    ASSERT_TRUE(config_add_line(menu.data(), menu.size(), "DEVICE=X.SYS", out, sizeof(out), &n));
    EXPECT_EQ(std::string(out, n), menu + "[COMMON]\r\nDEVICE=X.SYS\r\n");

    std::string common = "[MENU]\r\nMENUITEM=A\r\n[COMMON]\r\nFILES=40\r\n";

    ASSERT_TRUE(config_add_line(common.data(), common.size(), "DEVICE=X.SYS", out, sizeof(out), &n));
    EXPECT_EQ(std::string(out, n), common + "DEVICE=X.SYS\r\n");

    EXPECT_FALSE(config_add_line(common.data(), common.size(), "DEVICE=X.SYS", out, 8, &n));
}