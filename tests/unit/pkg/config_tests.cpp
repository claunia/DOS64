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
 * @brief Tests of PKG's rewriting of the lines that load a driver an upgrade renamed: SMB.SYS, now SMB.IFS (D392).
 */

#include <cstdlib>
#include <string>

#include <gtest/gtest.h>

extern "C"
{
#include "pkg.h"
}

namespace
{
/** The text after the rewriting, and how many lines changed. */
std::string renamed(const std::string &text, bool autoexec, unsigned *changed)
{
    size_t size = 0;
    char  *out  = pkg_rename_drivers(text.data(), text.size(), autoexec, &size, changed);

    EXPECT_NE(out, nullptr);

    std::string result(out ? out : "", out ? size : 0);

    std::free(out);
    return result;
}
}  // namespace

TEST(RenamedDrivers, DeviceLineBecomesIfs)
{
    unsigned changed;

    EXPECT_EQ(renamed("FILES=40\r\nDEVICE=C:\\DOS64\\SMB.SYS /Q\r\nBUFFERS=20\r\n", false, &changed),
              "FILES=40\r\nIFS=C:\\DOS64\\SMB.IFS /Q\r\nBUFFERS=20\r\n");
    EXPECT_EQ(changed, 1u);
}

TEST(RenamedDrivers, HighOptionsAreDropped)
{
    unsigned changed;

    EXPECT_EQ(renamed("devicehigh = /L:1,12048 /S c:\\dos64\\smb.sys\n", false, &changed), "IFS=c:\\dos64\\SMB.IFS\n");
    EXPECT_EQ(changed, 1u);
    EXPECT_EQ(renamed("HIDEVICE=SIZE=4000 SMB.SYS", false, &changed), "IFS=SMB.IFS");
    EXPECT_EQ(changed, 1u);
}

TEST(RenamedDrivers, PromptsAndMenusAreKept)
{
    unsigned changed;

    EXPECT_EQ(renamed("[NET]\n  ?\"Network client\" DEVICE=C:\\DOS64\\SMB.SYS\nDEVICE?=D:\\SMB.SYS\n", false, &changed),
              "[NET]\n  ?\"Network client\" IFS=C:\\DOS64\\SMB.IFS\nIFS?=D:\\SMB.IFS\n");
    EXPECT_EQ(changed, 2u);
}

TEST(RenamedDrivers, OtherLinesStay)
{
    unsigned          changed;
    const std::string text = "DEVICE=C:\\DOS64\\VIRTIO.SYS\nREM DEVICE=C:\\DOS64\\SMB.SYS\nDEVICE=C:\\SMB.SYSX\n"
                             "INSTALL=C:\\DOS64\\SMB.SYS\nIFS=C:\\DOS64\\SMB.IFS";

    EXPECT_EQ(renamed(text, false, &changed), text);
    EXPECT_EQ(changed, 0u);
}

TEST(RenamedDrivers, DevloadLines)
{
    unsigned changed;

    EXPECT_EQ(renamed("@ECHO OFF\r\nDEVLOAD C:\\DOS64\\SMB.SYS /Q\r\n@devload.com /H smb.sys\r\n", true, &changed),
              "@ECHO OFF\r\nDEVLOAD C:\\DOS64\\SMB.IFS /Q\r\n@devload.com /H SMB.IFS\r\n");
    EXPECT_EQ(changed, 2u);
}

TEST(RenamedDrivers, OtherCommandsStay)
{
    unsigned          changed;
    const std::string text = "COPY C:\\DOS64\\SMB.SYS A:\\\nDEVLOAD C:\\DOS64\\VIRTIO.SYS\nDEVLOAD\n";

    EXPECT_EQ(renamed(text, true, &changed), text);
    EXPECT_EQ(changed, 0u);
}