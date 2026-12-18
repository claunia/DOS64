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
 * @file smbfs_tests.cpp
 * @brief Tests of lib/smb's volume: its times and statuses. Its operations are tried against Samba in LEMU.
 */

#include <gtest/gtest.h>

#include "smb/smbfs.h"

TEST(SmbFs, ConvertsFiletimesToDosTimes)
{
    fs_time t;

    // 1000000000 seconds after 1970 is 2001-09-09 01:46:40 UTC.
    smbfs_time(nullptr, smb_unix_to_filetime(1000000000) + 1234567, &t);
    EXPECT_EQ(2001, t.year);
    EXPECT_EQ(9, t.month);
    EXPECT_EQ(9, t.day);
    EXPECT_EQ(1, t.hour);
    EXPECT_EQ(46, t.minute);
    EXPECT_EQ(40, t.second);
    EXPECT_EQ(12, t.hundredths);
    EXPECT_EQ(smb_unix_to_filetime(1000000000) + 1200000, smbfs_filetime(nullptr, &t));

    // A leap day, and the first day of 1980, DOS's first.
    fs_time leap = {2024, 2, 29, 12, 0, 0, 0};

    smbfs_time(nullptr, smbfs_filetime(nullptr, &leap), &t);
    EXPECT_EQ(29, t.day);
    EXPECT_EQ(2, t.month);

    smbfs_time(nullptr, smb_unix_to_filetime(315532800), &t);
    EXPECT_EQ(1980, t.year);
    EXPECT_EQ(1, t.month);
    EXPECT_EQ(1, t.day);

    // No time is no time.
    smbfs_time(nullptr, 0, &t);
    EXPECT_EQ(0, t.year);
    EXPECT_EQ(0u, smbfs_filetime(nullptr, &t));
}

namespace
{
int64_t AnHourAhead(int64_t seconds) { return seconds + 3600; }

int64_t AnHourBehind(int64_t seconds) { return seconds - 3600; }
}  // namespace

TEST(SmbFs, KeepsLocalTime)
{
    smbfs_host host = {};

    host.to_local   = AnHourAhead;
    host.from_local = AnHourBehind;

    fs_time t;

    smbfs_time(&host, smb_unix_to_filetime(0), &t);
    EXPECT_EQ(1970, t.year);
    EXPECT_EQ(1, t.hour);
    EXPECT_EQ(smb_unix_to_filetime(0), smbfs_filetime(&host, &t));
}

TEST(SmbFs, MapsStatuses)
{
    EXPECT_EQ(FS_OK, smbfs_status(SMB_STATUS_SUCCESS));
    EXPECT_EQ(FS_NOT_FOUND, smbfs_status(SMB_STATUS_OBJECT_NAME_NOT_FOUND));
    EXPECT_EQ(FS_NOT_FOUND, smbfs_status(SMB_STATUS_OBJECT_PATH_NOT_FOUND));
    EXPECT_EQ(FS_EXISTS, smbfs_status(SMB_STATUS_OBJECT_NAME_COLLISION));
    EXPECT_EQ(FS_READ_ONLY, smbfs_status(SMB_STATUS_ACCESS_DENIED));
    EXPECT_EQ(FS_NOT_EMPTY, smbfs_status(SMB_STATUS_DIRECTORY_NOT_EMPTY));
    EXPECT_EQ(FS_NO_SPACE, smbfs_status(SMB_STATUS_DISK_FULL));
    EXPECT_EQ(FS_NOT_READY, smbfs_status(SMB_STATUS_CONNECTION_FAILED));
    EXPECT_EQ(FS_IO_ERROR, smbfs_status(0xC0000001u));
}