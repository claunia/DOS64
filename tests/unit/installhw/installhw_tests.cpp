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
 * @brief Tests of INSTALLHW's reading of drivers' .hwids sections, its matching and CONFIG.SYS's lines.
 */

extern "C"
{
#include "installhw.h"
}

#include <gtest/gtest.h>
#include <cstring>
#include <string>
#include <vector>

namespace
{
/// A PE32+ image as lld makes a driver: headers, then .rdata with the tables, then .hwids with their records.
constexpr uint64_t ImageBase = 0x180000000ull;
constexpr uint32_t RdataRva = 0x2000, RdataFile = 0x400, HwidsRva = 0x3000, HwidsFile = 0x600;

void put16(std::vector<uint8_t> &f, size_t at, uint16_t v)
{
    f[at]     = (uint8_t)v;
    f[at + 1] = (uint8_t)(v >> 8);
}

void put32(std::vector<uint8_t> &f, size_t at, uint32_t v)
{
    for(int i = 0; i < 4; i++) f[at + i] = (uint8_t)(v >> (8 * i));
}

void put64(std::vector<uint8_t> &f, size_t at, uint64_t v)
{
    put32(f, at, (uint32_t)v);
    put32(f, at + 4, (uint32_t)(v >> 32));
}

void section(std::vector<uint8_t> &f, size_t at, const char *name, uint32_t rva, uint32_t size, uint32_t file)
{
    std::memcpy(&f[at], name, std::strlen(name));
    put32(f, at + 8, size);
    put32(f, at + 12, rva);
    put32(f, at + 16, 0x200);
    put32(f, at + 20, file);
}

std::vector<uint8_t> driver(bool with_hwids = true)
{
    std::vector<uint8_t> f(0x800, 0);

    f[0] = 'M';
    f[1] = 'Z';
    put32(f, 0x3C, 0x80);
    std::memcpy(&f[0x80], "PE\0\0", 4);
    put16(f, 0x80 + 6, with_hwids ? 2 : 1);  // Sections.
    put16(f, 0x80 + 20, 240);                // The optional header's size.
    put16(f, 0x80 + 24, 0x20B);
    put64(f, 0x80 + 24 + 24, ImageBase);
    section(f, 0x80 + 24 + 240, ".rdata", RdataRva, 0x100, RdataFile);

    // A PCI table (Linux's pci_device_id, 28 bytes on DOS64) of one ID and one class, ended by zeros.
    uint32_t pci[3][7] = {
        {0x8086, 0x100E, DOS64_HWIDS_ANY, DOS64_HWIDS_ANY, 0, 0, 7},
        {DOS64_HWIDS_ANY, DOS64_HWIDS_ANY, DOS64_HWIDS_ANY, DOS64_HWIDS_ANY, 0x040300, 0xFFFF00, 0},
        {}
    };
    std::memcpy(&f[RdataFile], pci, sizeof(pci));

    // A USB class table of one entry.
    uint8_t classes[4] = {0x02, 0x06, 0x00, 0};
    std::memcpy(&f[RdataFile + 0x80], classes, sizeof(classes));

    if(with_hwids)
    {
        section(f, 0x80 + 24 + 240 + 40, ".hwids", HwidsRva, 48, HwidsFile);

        size_t r = HwidsFile;

        put32(f, r, DOS64_HWIDS_MAGIC);
        put16(f, r + 4, DOS64_HWIDS_PCI);
        put16(f, r + 6, 28);
        put32(f, r + 8, 3);
        put64(f, r + 16, ImageBase + RdataRva);
        r += 24;
        put32(f, r, DOS64_HWIDS_MAGIC);
        put16(f, r + 4, DOS64_HWIDS_USB_CLASS);
        put16(f, r + 6, 4);
        put32(f, r + 8, 1);
        put64(f, r + 16, ImageBase + RdataRva + 0x80);
    }

    return f;
}

bool read_bytes(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    auto *f = static_cast<std::vector<uint8_t> *>(context);

    if((size_t)offset + length > f->size()) return false;

    std::memcpy(buffer, f->data() + offset, length);
    return true;
}
}  // namespace

TEST(InstallhwDriver, ReadsTheTablesTheRecordsName)
{
    auto     file = driver();
    hw_match m[16];
    unsigned n = hw_read_driver(read_bytes, &file, m, 16);

    ASSERT_EQ(n, 3u);  // The table's last entry, of zeros, is left out.
    EXPECT_EQ(m[0].kind, DOS64_HWIDS_PCI);
    EXPECT_EQ(m[0].pci.vendor, 0x8086u);
    EXPECT_EQ(m[0].pci.device, 0x100Eu);
    EXPECT_EQ(m[1].pci.class_code, 0x040300u);
    EXPECT_EQ(m[1].pci.class_mask, 0xFFFF00u);
    EXPECT_EQ(m[2].kind, DOS64_HWIDS_USB_CLASS);
    EXPECT_EQ(m[2].usb_class.subclass, 0x06);
}

TEST(InstallhwDriver, ADriverWithoutHwidsDeclaresNothing)
{
    auto     file = driver(false);
    hw_match m[16];

    EXPECT_EQ(hw_read_driver(read_bytes, &file, m, 16), 0u);

    std::vector<uint8_t> junk(64, 0x41);

    EXPECT_EQ(hw_read_driver(read_bytes, &junk, m, 16), 0u);
}

TEST(InstallhwMatch, PciByIdAndByClass)
{
    auto     file = driver();
    hw_match m[16];

    hw_read_driver(read_bytes, &file, m, 16);

    dos64_pci_function e1000 = {};
    e1000.vendor_id          = 0x8086;
    e1000.device_id          = 0x100E;
    e1000.class_code         = 0x02;

    dos64_pci_function hda = {};
    hda.vendor_id          = 0x1002;
    hda.device_id          = 0xAAE0;
    hda.class_code         = 0x04;
    hda.subclass           = 0x03;

    EXPECT_TRUE(hw_fits_pci(&m[0], &e1000));
    EXPECT_FALSE(hw_fits_pci(&m[0], &hda));
    EXPECT_TRUE(hw_fits_pci(&m[1], &hda));
    EXPECT_FALSE(hw_fits_pci(&m[1], &e1000));
}

TEST(InstallhwMatch, UsbByIdAndByInterfaceClass)
{
    dos64_usb_device_info d = {};
    d.vendor_id             = 0x0B95;
    d.product_id            = 0x772B;
    d.interface_count       = 2;
    d.interfaces[1]         = {1, 0x02, 0x06, 0x00};

    hw_match id = {};
    id.kind     = DOS64_HWIDS_USB_ID;
    id.usb      = {0x0B95, 0x772B};

    hw_match ecm  = {};
    ecm.kind      = DOS64_HWIDS_USB_CLASS;
    ecm.usb_class = {0x02, 0x06, 0x00, 0};

    hw_match ncm  = {};
    ncm.kind      = DOS64_HWIDS_USB_CLASS;
    ncm.usb_class = {0x02, 0x0D, 0x00, 0};

    EXPECT_TRUE(hw_fits_usb(&id, &d));
    EXPECT_TRUE(hw_fits_usb(&ecm, &d));
    EXPECT_FALSE(hw_fits_usb(&ncm, &d));
}

TEST(InstallhwMatch, AcpiByHidOrCidWhenPresent)
{
    dos64_acpi_device_info d = {};
    std::strcpy(d.hid, "PNP0A08");
    std::strcpy(d.cids[0], "PNP0A03");
    d.cid_count = 1;
    d.status    = 0x0F;

    hw_match m = {};
    m.kind     = DOS64_HWIDS_ACPI;
    std::strcpy(m.acpi, "pnp0a03");

    EXPECT_TRUE(hw_fits_acpi(&m, &d));

    d.status = 0;
    EXPECT_FALSE(hw_fits_acpi(&m, &d));
}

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