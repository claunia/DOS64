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
 * @file io_attr.cpp
 * @brief FILEATTR, IOCTL and the device errors ERDEV reports, as QBasic 1.1 gave them (D339).
 */

#include "io_helpers.h"

namespace
{
TEST_F(RbasicIo, FileattrModes)
{
    rb_long v;
    EXPECT_EQ(open("A.DAT", RBIO_OUTPUT, 1), RB_OK);
    EXPECT_EQ(rbio_fileattr(&h.io, 1, 1, &v), RB_OK);
    EXPECT_EQ(v, 2);
    EXPECT_EQ(rbio_close(&h.io, 1), RB_OK);

    const struct
    {
        rbio_mode mode;
        rb_long   attr;
    } modes[] = {
        { RBIO_INPUT,  1},
        {RBIO_OUTPUT,  2},
        {RBIO_RANDOM,  4},
        {RBIO_APPEND,  8},
        {RBIO_BINARY, 32}
    };

    for(const auto &m : modes)
    {
        EXPECT_EQ(open("A.DAT", m.mode, 3), RB_OK);
        EXPECT_EQ(rbio_fileattr(&h.io, 3, 1, &v), RB_OK);
        EXPECT_EQ(v, m.attr);
        EXPECT_EQ(rbio_close(&h.io, 3), RB_OK);
    }
}

TEST_F(RbasicIo, FileattrHandles)
{
    rb_long v;
    // Files and printers take DOS's handles from 5, the lowest free; QBasic's own devices have none
    EXPECT_EQ(open("A.DAT", RBIO_OUTPUT, 9), RB_OK);
    EXPECT_EQ(open("B.DAT", RBIO_OUTPUT, 2), RB_OK);
    EXPECT_EQ(open("SCRN:", RBIO_OUTPUT, 4), RB_OK);
    EXPECT_EQ(open("LPT1:", RBIO_OUTPUT, 3), RB_OK);
    EXPECT_EQ(rbio_fileattr(&h.io, 9, 2, &v), RB_OK);
    EXPECT_EQ(v, 5);
    EXPECT_EQ(rbio_fileattr(&h.io, 2, 2, &v), RB_OK);
    EXPECT_EQ(v, 6);
    EXPECT_EQ(rbio_fileattr(&h.io, 4, 2, &v), RB_OK);
    EXPECT_EQ(v, 0);
    EXPECT_EQ(rbio_fileattr(&h.io, 3, 2, &v), RB_OK);
    EXPECT_EQ(v, 7);
    EXPECT_EQ(rbio_close(&h.io, 2), RB_OK);
    EXPECT_EQ(open("C.DAT", RBIO_OUTPUT, 1), RB_OK);
    EXPECT_EQ(rbio_fileattr(&h.io, 1, 2, &v), RB_OK);
    EXPECT_EQ(v, 6);
    EXPECT_EQ(rbio_fileattr(&h.io, 1, 0, &v), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(rbio_fileattr(&h.io, 1, 3, &v), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(rbio_fileattr(&h.io, 8, 1, &v), RB_ERR_BAD_FILE_NAME_OR_NUMBER);
    EXPECT_EQ(rbio_fileattr(&h.io, 0, 1, &v), RB_ERR_BAD_FILE_NAME_OR_NUMBER);
}

TEST_F(RbasicIo, IoctlTakesNothing)
{
    EXPECT_EQ(open("A.DAT", RBIO_OUTPUT, 1), RB_OK);
    EXPECT_EQ(open("LPT1:", RBIO_OUTPUT, 2), RB_OK);
    EXPECT_EQ(open("KYBD:", RBIO_INPUT, 3), RB_OK);
    for(int n = 1; n <= 3; n++) EXPECT_EQ(rbio_ioctl(&h.io, n), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(rbio_ioctl(&h.io, 4), RB_ERR_BAD_FILE_NAME_OR_NUMBER);
    EXPECT_EQ(rbio_ioctl(&h.io, 0), RB_ERR_BAD_FILE_NAME_OR_NUMBER);
}

TEST_F(RbasicIo, MissingPrinterIsADeviceError)
{
    EXPECT_EQ(h.io.erdev, 0);
    EXPECT_EQ(open("NOSUCH.TXT", RBIO_INPUT, 1), RB_ERR_FILE_NOT_FOUND);
    EXPECT_EQ(h.io.erdev, 0);
    EXPECT_EQ(open("LPT3:", RBIO_OUTPUT, 1), RB_ERR_DEVICE_UNAVAILABLE);
    EXPECT_EQ(h.io.erdev, 1);
    EXPECT_STREQ(h.io.erdev_name, "LPT3");
}
}  // namespace