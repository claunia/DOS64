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
 * @file ids_tests.cpp
 * @brief Unit tests for SYSINFO's PCI and USB names, on the database made from pciids and usbids.
 */

#include <cstdio>
#include <cstring>
#include <string>

#include <gtest/gtest.h>

#include "ids.h"

namespace
{

class Ids : public ::testing::Test
{
protected:
    ids *db = nullptr;

    void SetUp() override
    {
        db = ids_open(DOS64_SYSINFO_IDS);
        ASSERT_NE(db, nullptr);
    }

    void TearDown() override { ids_close(db); }
};

std::string text(const char *s) { return s ? s : "(none)"; }

}  // namespace

TEST_F(Ids, Versions)
{
    EXPECT_FALSE(std::string(ids_pci_version(db)).empty());
    EXPECT_FALSE(std::string(ids_usb_version(db)).empty());
    EXPECT_NE(std::string(ids_notice(db, false)).find("3-clause BSD"), std::string::npos)
        << "pci.ids's license is kept with its data";
    EXPECT_NE(std::string(ids_notice(db, true)).find("List of USB ID"), std::string::npos);
}

TEST_F(Ids, PciNames)
{
    EXPECT_EQ(text(ids_pci_vendor(db, 0x8086)), "Intel Corporation");
    EXPECT_EQ(text(ids_pci_vendor(db, 0x1af4)), "Red Hat, Inc.");
    EXPECT_EQ(text(ids_pci_device(db, 0x8086, 0x100e)), "82540EM Gigabit Ethernet Controller");
    EXPECT_EQ(text(ids_pci_device(db, 0x8086, 0x2922)),
              "82801IR/IO/IH (ICH9R/DO/DH) 6 port SATA Controller [AHCI mode]");
    EXPECT_EQ(ids_pci_vendor(db, 0x0000), nullptr);
    EXPECT_EQ(ids_pci_device(db, 0x8086, 0xfffe), nullptr);

    // A subsystem: QEMU's e1000, as its emulated card says.
    EXPECT_EQ(text(ids_pci_subsystem(db, 0x8086, 0x100e, 0x8086, 0x001e)), "PRO/1000 MT Desktop Adapter");
}

TEST_F(Ids, PciClasses)
{
    const char *c, *s, *i;

    ids_pci_class(db, 0x01, 0x06, 0x01, &c, &s, &i);
    EXPECT_EQ(text(c), "Mass storage controller");
    EXPECT_EQ(text(s), "SATA controller");
    EXPECT_EQ(text(i), "AHCI 1.0");

    ids_pci_class(db, 0x0c, 0x03, 0x30, &c, &s, &i);
    EXPECT_EQ(text(s), "USB controller");
    EXPECT_EQ(text(i), "XHCI");

    ids_pci_class(db, 0x02, 0x00, 0x77, &c, &s, &i);
    EXPECT_EQ(text(s), "Ethernet controller");
    EXPECT_EQ(i, nullptr) << "no such interface";
}

TEST_F(Ids, UsbNames)
{
    EXPECT_EQ(text(ids_usb_vendor(db, 0x046d)), "Logitech, Inc.");
    EXPECT_EQ(text(ids_usb_vendor(db, 0x0627)), "Adomax Technology Co., Ltd");
    EXPECT_EQ(text(ids_usb_product(db, 0x0627, 0x0001)), "QEMU Tablet");
    EXPECT_EQ(ids_usb_product(db, 0x046d, 0xfffe), nullptr);

    const char *c, *s, *p;

    ids_usb_class(db, 0x09, 0x00, 0x02, &c, &s, &p);
    EXPECT_EQ(text(c), "Hub");
    EXPECT_EQ(text(p), "TT per port");

    ids_usb_class(db, 0x08, 0x06, 0x50, &c, &s, &p);
    EXPECT_EQ(text(c), "Mass Storage");
    EXPECT_EQ(text(s), "SCSI");
    EXPECT_EQ(text(p), "Bulk-Only");
}

TEST(IdsFile, RefusesOtherFiles)
{
    EXPECT_EQ(ids_open("/nonexistent/SYSINFO.IDS"), nullptr);

    std::string path = ::testing::TempDir() + "notids.bin";
    FILE       *f    = std::fopen(path.c_str(), "wb");

    std::fputs("not a database at all", f);
    std::fclose(f);
    EXPECT_EQ(ids_open(path.c_str()), nullptr);
    std::remove(path.c_str());
}