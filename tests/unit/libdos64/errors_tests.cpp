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
 * @file errors_tests.cpp
 * @brief Unit tests for libdos64's errno values of DOS64's error codes.
 */

#include <cerrno>

#include <gtest/gtest.h>

#include <dos64/dos64.h>

TEST(Errors, NegatedOrNot)
{
    EXPECT_EQ(dos64_to_errno(-DOS64_E_FILE_NOT_FOUND), ENOENT);
    EXPECT_EQ(dos64_to_errno(DOS64_E_FILE_NOT_FOUND), ENOENT);
}

TEST(Errors, EachKind)
{
    EXPECT_EQ(dos64_to_errno(-DOS64_E_PATH_NOT_FOUND), ENOENT);
    EXPECT_EQ(dos64_to_errno(-DOS64_E_ACCESS_DENIED), EACCES);
    EXPECT_EQ(dos64_to_errno(-DOS64_E_INVALID_HANDLE), EBADF);
    EXPECT_EQ(dos64_to_errno(-DOS64_E_NO_AUDIO), ENODEV);
    EXPECT_EQ(dos64_to_errno(-DOS64_E_NO_MEMORY), ENOMEM);
    EXPECT_EQ(dos64_to_errno(-DOS64_E_NOT_SAME_DEVICE), EXDEV);
    EXPECT_EQ(dos64_to_errno(-DOS64_E_WRITE_PROTECT), EROFS);
    EXPECT_EQ(dos64_to_errno(-DOS64_E_DISK_FULL), ENOSPC);
    EXPECT_EQ(dos64_to_errno(-DOS64_E_FILE_EXISTS), EEXIST);
    EXPECT_EQ(dos64_to_errno(-DOS64_E_DIRECTORY_NOT_EMPTY), ENOTEMPTY);
    EXPECT_EQ(dos64_to_errno(-DOS64_E_NOT_SUPPORTED), ENOTSUP);
    EXPECT_EQ(dos64_to_errno(-DOS64_E_INVALID_DATA), EINVAL);
    EXPECT_EQ(dos64_to_errno(-DOS64_E_WOULD_BLOCK), EAGAIN);
    EXPECT_EQ(dos64_to_errno(-DOS64_E_CONNECTION_REFUSED), ECONNREFUSED);
    EXPECT_EQ(dos64_to_errno(-DOS64_E_CONNECTION_RESET), ECONNRESET);
    EXPECT_EQ(dos64_to_errno(-DOS64_E_TIMED_OUT), ETIMEDOUT);
    EXPECT_EQ(dos64_to_errno(-DOS64_E_NOT_CONNECTED), ENOTCONN);
    EXPECT_EQ(dos64_to_errno(-DOS64_E_ADDRESS_IN_USE), EADDRINUSE);
    EXPECT_EQ(dos64_to_errno(-DOS64_E_HOST_UNREACHABLE), EHOSTUNREACH);
    EXPECT_EQ(dos64_to_errno(-DOS64_E_INTERRUPTED), EINTR);
}