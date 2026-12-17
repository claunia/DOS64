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
 * @file dpmi_tests.cpp
 * @brief Unit tests for the checks and computations on DPMI clients' segment descriptors.
 */

#include <gtest/gtest.h>

#include <dpmi/descriptor.h>

namespace
{
constexpr uint64_t flat_code32 = 0x00CFFA000000FFFFULL;  // Base 0, 4 GiB, DPL 3, readable code, 32-bit.
constexpr uint64_t flat_data32 = 0x00CFF2000000FFFFULL;  // The same as writable data.
}  // namespace

TEST(DpmiDescriptor, FlatSegments)
{
    EXPECT_TRUE(dpmi_descriptor_allowed(flat_code32));
    EXPECT_TRUE(dpmi_descriptor_loadable(flat_code32, DPMI_SEGMENT_CODE));
    EXPECT_FALSE(dpmi_descriptor_loadable(flat_code32, DPMI_SEGMENT_STACK));
    EXPECT_TRUE(dpmi_descriptor_loadable(flat_code32, DPMI_SEGMENT_DATA));
    EXPECT_EQ(dpmi_descriptor_base(flat_code32), 0u);
    EXPECT_EQ(dpmi_descriptor_limit(flat_code32), 0xFFFFFFFFu);
    EXPECT_TRUE(dpmi_descriptor_32bit(flat_code32));

    EXPECT_TRUE(dpmi_descriptor_loadable(flat_data32, DPMI_SEGMENT_STACK));
    EXPECT_TRUE(dpmi_descriptor_loadable(flat_data32, DPMI_SEGMENT_DATA));
    EXPECT_FALSE(dpmi_descriptor_loadable(flat_data32, DPMI_SEGMENT_CODE));
}

TEST(DpmiDescriptor, RefusesWhatLeavesRing3)
{
    EXPECT_FALSE(dpmi_descriptor_allowed(0x00CF9A000000FFFFULL));  // DPL 0 code.
    EXPECT_FALSE(dpmi_descriptor_allowed(0x00CFD2000000FFFFULL));  // DPL 2 data.
    EXPECT_FALSE(dpmi_descriptor_allowed(0x0000EC0008001000ULL));  // A DPL 3 call gate.
    EXPECT_FALSE(dpmi_descriptor_allowed(0x0000E90000000067ULL));  // A TSS.
    EXPECT_FALSE(dpmi_descriptor_allowed(0x00AFFA000000FFFFULL));  // 64-bit code.
}

TEST(DpmiDescriptor, NotPresentIsAllowedButNotLoadable)
{
    const uint64_t absent = flat_code32 & ~(0x80ULL << 40);

    EXPECT_TRUE(dpmi_descriptor_allowed(absent));
    EXPECT_TRUE(dpmi_descriptor_allowed(0));
    EXPECT_FALSE(dpmi_descriptor_loadable(absent, DPMI_SEGMENT_CODE));
    EXPECT_FALSE(dpmi_descriptor_loadable(0, DPMI_SEGMENT_DATA));
}

TEST(DpmiDescriptor, ReadAndWriteRights)
{
    const uint64_t execute_only = 0x00CFF8000000FFFFULL;
    const uint64_t read_only    = 0x00CFF0000000FFFFULL;

    EXPECT_TRUE(dpmi_descriptor_loadable(execute_only, DPMI_SEGMENT_CODE));
    EXPECT_FALSE(dpmi_descriptor_loadable(execute_only, DPMI_SEGMENT_DATA));
    EXPECT_TRUE(dpmi_descriptor_loadable(read_only, DPMI_SEGMENT_DATA));
    EXPECT_FALSE(dpmi_descriptor_loadable(read_only, DPMI_SEGMENT_STACK));
}

TEST(DpmiDescriptor, BaseAndLimit)
{
    // Base 12345678h, limit 0ABCDh in bytes, 16-bit data.
    const uint64_t d = 0x1200F2345678ABCDULL;

    EXPECT_EQ(dpmi_descriptor_base(d), 0x12345678u);
    EXPECT_EQ(dpmi_descriptor_limit(d), 0xABCDu);
    EXPECT_FALSE(dpmi_descriptor_32bit(d));
}

TEST(DpmiDescriptor, MakeRoundTrips)
{
    const uint64_t small = dpmi_descriptor_make(0x12345678, 0xFFFF, false, false);

    EXPECT_EQ(small, 0x1200F3345678FFFFULL);
    EXPECT_EQ(dpmi_descriptor_base(small), 0x12345678u);
    EXPECT_EQ(dpmi_descriptor_limit(small), 0xFFFFu);
    EXPECT_TRUE(dpmi_descriptor_loadable(small, DPMI_SEGMENT_STACK));

    const uint64_t big = dpmi_descriptor_make(0x100000, 0x3FFFFF, true, true);

    EXPECT_EQ(dpmi_descriptor_base(big), 0x100000u);
    EXPECT_EQ(dpmi_descriptor_limit(big), 0x3FFFFFu);
    EXPECT_TRUE(dpmi_descriptor_32bit(big));
    EXPECT_TRUE(dpmi_descriptor_loadable(big, DPMI_SEGMENT_CODE));
}