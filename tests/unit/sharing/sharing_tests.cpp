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
 * @file sharing_tests.cpp
 * @brief Tests of file sharing modes: table 01403 of Ralf Brown's Interrupt List.
 */

extern "C"
{
#include "proc/sharing.h"
}

#include <dos64/syscalls.h>
#include <gtest/gtest.h>

namespace
{
constexpr uint32_t R = DOS64_OPEN_READ, W = DOS64_OPEN_WRITE, RW = DOS64_OPEN_READ_WRITE;
constexpr uint32_t COMPAT = DOS64_OPEN_SHARE_COMPAT, ALL = DOS64_OPEN_SHARE_DENY_ALL,
                   WRITE = DOS64_OPEN_SHARE_DENY_WRITE, READ = DOS64_OPEN_SHARE_DENY_READ,
                   NONE = DOS64_OPEN_SHARE_DENY_NONE;
}  // namespace

TEST(Sharing, CompatibilityModeOpensTogether)
{
    EXPECT_EQ(share_check(COMPAT | R, COMPAT | RW, false), SHARE_ALLOWED);
    EXPECT_EQ(share_check(COMPAT | RW, COMPAT | W, false), SHARE_ALLOWED);
    // A program opening in compatibility mode a file another has open in another mode: a critical error.
    EXPECT_EQ(share_check(NONE | RW, COMPAT | R, false), SHARE_CRITICAL);
    EXPECT_EQ(share_check(ALL | R, COMPAT | R, false), SHARE_CRITICAL);
    // The other way round, refused.
    EXPECT_EQ(share_check(COMPAT | R, NONE | R, false), SHARE_REFUSED);
}

TEST(Sharing, DenyModesMatchWhatTheyAllow)
{
    // Deny all lets no one in.
    EXPECT_EQ(share_check(ALL | R, ALL | R, false), SHARE_REFUSED);
    EXPECT_EQ(share_check(ALL | R, NONE | R, false), SHARE_REFUSED);
    // Deny write, read open first: a second reader that denies write or none comes in; a writer does not.
    EXPECT_EQ(share_check(WRITE | R, WRITE | R, false), SHARE_ALLOWED);
    EXPECT_EQ(share_check(WRITE | R, NONE | R, false), SHARE_ALLOWED);
    EXPECT_EQ(share_check(WRITE | R, NONE | W, false), SHARE_REFUSED);
    // Deny read, write open first: a second writer that denies read or none.
    EXPECT_EQ(share_check(READ | W, READ | W, false), SHARE_ALLOWED);
    EXPECT_EQ(share_check(READ | W, NONE | R, false), SHARE_REFUSED);
    // Deny none, both open first: only deny none, for anything.
    EXPECT_EQ(share_check(NONE | RW, NONE | RW, false), SHARE_ALLOWED);
    EXPECT_EQ(share_check(NONE | RW, WRITE | R, false), SHARE_REFUSED);
    // Deny none, write open first: deny read opens to write, and deny none any.
    EXPECT_EQ(share_check(NONE | W, READ | RW, false), SHARE_ALLOWED);
    EXPECT_EQ(share_check(NONE | W, READ | R, false), SHARE_ALLOWED);
}

TEST(Sharing, ReadOnlyFilesLetReadersIn)
{
    // Table 01403's 1: compatibility reading first, a deny write or deny none reader second.
    EXPECT_EQ(share_check(COMPAT | R, WRITE | R, true), SHARE_ALLOWED);
    EXPECT_EQ(share_check(COMPAT | R, WRITE | R, false), SHARE_REFUSED);
    // Its 2: a deny write or deny none reader first, compatibility reading second.
    EXPECT_EQ(share_check(NONE | R, COMPAT | R, true), SHARE_ALLOWED);
    EXPECT_EQ(share_check(NONE | R, COMPAT | R, false), SHARE_CRITICAL);
}

TEST(Sharing, ModesThatAreNoneAreRefused)
{
    EXPECT_TRUE(share_valid(NONE | RW));
    EXPECT_FALSE(share_valid(0x0050));
    EXPECT_FALSE(share_valid(0x0070));
    EXPECT_EQ(share_check(0x0050 | R, NONE | R, false), SHARE_REFUSED);
    EXPECT_EQ(share_check(NONE | DOS64_OPEN_ACCESS, NONE | R, false), SHARE_REFUSED);
}