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
 * @file vendorid_tests.cpp
 * @brief Tests of the kernel's list of the Bluetooth controllers that need their vendor's setup, and of its reading of
 * whether one runs its firmware already (D377).
 */

#include <gtest/gtest.h>

#include <vector>

#include "vendorid.h"

TEST(BtVendorKind, IntelsBootloadersAndRealteksChipsNeedTheirSetup)
{
    EXPECT_EQ(bt_vendor_kind_of(0x8087, 0x0032), BT_VENDOR_INTEL);  // AX210.
    EXPECT_EQ(bt_vendor_kind_of(0x8087, 0x0029), BT_VENDOR_INTEL);  // AX200.
    EXPECT_EQ(bt_vendor_kind_of(0x8087, 0x07DC), BT_VENDOR_NONE);   // 7260: answers as it is.
    EXPECT_EQ(bt_vendor_kind_of(0x0BDA, 0x8771), BT_VENDOR_REALTEK);
    EXPECT_EQ(bt_vendor_kind_of(0x0BDA, 0x1234), BT_VENDOR_REALTEK);  // Any of Realtek's.
    EXPECT_EQ(bt_vendor_kind_of(0x2357, 0x0604), BT_VENDOR_REALTEK);  // TP-Link's UB500, an RTL8761BU.
    EXPECT_EQ(bt_vendor_kind_of(0x0A12, 0x0001), BT_VENDOR_NONE);     // CSR8510.
    EXPECT_STREQ(bt_vendor_driver(BT_VENDOR_INTEL), "BTINTEL.SYS");
    EXPECT_STREQ(bt_vendor_driver(BT_VENDOR_REALTEK), "BTRTL.SYS");
    EXPECT_EQ(bt_vendor_driver(BT_VENDOR_NONE), nullptr);
}

TEST(BtVendorIntel, TheImageTypeTellsTheFirmwareFromTheBootloader)
{
    // Status, then TLVs: a CNVi top, then the image type.
    std::vector<uint8_t> boot    = {0x00, 0x10, 0x04, 0x10, 0x04, 0x00, 0x00, 0x1C, 0x01, 0x01};
    std::vector<uint8_t> running = boot;

    running.back() = 0x03;
    EXPECT_EQ(bt_vendor_intel_operational(boot.data(), boot.size()), 0);
    EXPECT_EQ(bt_vendor_intel_operational(running.data(), running.size()), 1);

    // A failed command, a TLV cut short, and no image type.
    std::vector<uint8_t> failed = {0x01};
    std::vector<uint8_t> cut    = {0x00, 0x1C, 0x05, 0x03};
    std::vector<uint8_t> none   = {0x00, 0x10, 0x04, 0x10, 0x04, 0x00, 0x00};

    EXPECT_EQ(bt_vendor_intel_operational(failed.data(), failed.size()), -1);
    EXPECT_EQ(bt_vendor_intel_operational(cut.data(), cut.size()), -1);
    EXPECT_EQ(bt_vendor_intel_operational(none.data(), none.size()), -1);
}

TEST(BtVendorIntel, OlderControllersAnswerWithTheirFirmwareVariant)
{
    // Status, platform 37h, variant, revision, firmware variant, revision, build number, week, year, patch.
    std::vector<uint8_t> boot    = {0x00, 0x37, 0x11, 0x10, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00};
    std::vector<uint8_t> running = boot;

    running[4] = 0x23;
    EXPECT_EQ(bt_vendor_intel_operational(boot.data(), boot.size()), 0);
    EXPECT_EQ(bt_vendor_intel_operational(running.data(), running.size()), 1);
}

TEST(BtVendorRealtek, TheRomsSubversionWantsAPatch)
{
    // Status, HCI version, revision, LMP version, manufacturer (93, Realtek), LMP subversion.
    std::vector<uint8_t> rom     = {0x00, 0x0A, 0x0B, 0x00, 0x0A, 0x5D, 0x00, 0x61, 0x87};
    std::vector<uint8_t> patched = rom;

    patched[7] = 0x2E;
    patched[8] = 0xD9;
    EXPECT_TRUE(bt_vendor_realtek_rom(rom.data(), rom.size()));
    EXPECT_FALSE(bt_vendor_realtek_rom(patched.data(), patched.size()));
    EXPECT_FALSE(bt_vendor_realtek_rom(rom.data(), 8));
}