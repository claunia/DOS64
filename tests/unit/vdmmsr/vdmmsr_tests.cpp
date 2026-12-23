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
 * @file vdmmsr_tests.cpp
 * @brief Tests of the VDM's copy of the memory type range registers (msr.cpp).
 */

#include <cstdint>

#include <gtest/gtest.h>

#include "msr.h"

namespace
{

class VdmMsr : public ::testing::Test
{
protected:
    void SetUp() override { VDM_ResetMsrs(); }

    static uint64_t read(uint32_t msr)
    {
        uint64_t value = 0xDEADBEEF;

        EXPECT_TRUE(VDM_ReadMsr(msr, &value)) << std::hex << msr;
        return value;
    }
};

TEST_F(VdmMsr, CapabilitiesGiveEightVariableRangesFixedRangesAndWriteCombining)
{ EXPECT_EQ(read(VDM_MSR_MTRRCAP), 0x508u); }

TEST_F(VdmMsr, StartsWithMemoryWriteBackAndTheVgaWindowUncacheable)
{
    EXPECT_EQ(read(VDM_MSR_MTRR_DEF_TYPE), 0xC06u);
    EXPECT_EQ(read(0x250), 0x0606060606060606u);
    EXPECT_EQ(read(0x258), 0x0606060606060606u);
    EXPECT_EQ(read(0x259), 0u);

    for(uint32_t msr = 0x268; msr <= 0x26F; msr++) EXPECT_EQ(read(msr), 0x0505050505050505u);
}

TEST_F(VdmMsr, StartsWithTheLinearFramebufferUncacheableInTheFirstPair)
{
    EXPECT_EQ(read(0x200), 0xC0000000u);
    EXPECT_EQ(read(0x201), 0xFFF000800u);

    for(uint32_t msr = 0x202; msr <= 0x20F; msr++) EXPECT_EQ(read(msr), 0u);
}

TEST_F(VdmMsr, WritesReadBack)
{
    // FASTVID's write: the VGA window's first 32 KiB write-combining.
    EXPECT_TRUE(VDM_WriteMsr(0x259, 0x0101010100010101));
    EXPECT_EQ(read(0x259), 0x0101010100010101u);

    EXPECT_TRUE(VDM_WriteMsr(0x202, 0xC0000001));
    EXPECT_TRUE(VDM_WriteMsr(0x203, 0xFFFC00800));
    EXPECT_EQ(read(0x202), 0xC0000001u);
    EXPECT_EQ(read(0x203), 0xFFFC00800u);

    EXPECT_TRUE(VDM_WriteMsr(VDM_MSR_MTRR_DEF_TYPE, 0x800));
    EXPECT_EQ(read(VDM_MSR_MTRR_DEF_TYPE), 0x800u);
}

TEST_F(VdmMsr, ResetPutsTheStartBack)
{
    EXPECT_TRUE(VDM_WriteMsr(0x259, 0x0101010101010101));
    VDM_ResetMsrs();
    EXPECT_EQ(read(0x259), 0u);
}

TEST_F(VdmMsr, CapabilitiesAreReadOnly)
{
    EXPECT_FALSE(VDM_WriteMsr(VDM_MSR_MTRRCAP, 0));
    EXPECT_EQ(read(VDM_MSR_MTRRCAP), 0x508u);
}

TEST_F(VdmMsr, ReservedBitsAndTypesAreRefused)
{
    EXPECT_FALSE(VDM_WriteMsr(0x259, 0x0202020202020202));  // Type 2 is reserved.
    EXPECT_FALSE(VDM_WriteMsr(0x200, 0xC0000007));          // So is 7.
    EXPECT_FALSE(VDM_WriteMsr(0x200, 0xC0000100));          // Bits 8-11 of PHYSBASE.
    EXPECT_FALSE(VDM_WriteMsr(0x201, 0xFFF000801));         // Bits 0-10 of PHYSMASK.
    EXPECT_FALSE(VDM_WriteMsr(0x201, 0x1000000800));        // Past 36 bits.
    EXPECT_FALSE(VDM_WriteMsr(VDM_MSR_MTRR_DEF_TYPE, 0x1006));
    EXPECT_EQ(read(0x259), 0u);
    EXPECT_EQ(read(0x200), 0xC0000000u);
}

TEST_F(VdmMsr, OtherMsrsAreOutOfReach)
{
    uint64_t value = 0;

    for(const uint32_t msr : {0x10u, 0x1Bu, 0xFFu, 0x210u, 0x251u, 0x25Au, 0x267u, 0x270u, 0x277u, 0xC0000080u})
    {
        EXPECT_FALSE(VDM_ReadMsr(msr, &value)) << std::hex << msr;
        EXPECT_FALSE(VDM_WriteMsr(msr, 0)) << std::hex << msr;
    }
}

}  // namespace