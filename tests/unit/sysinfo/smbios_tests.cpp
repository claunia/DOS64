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
 * @file smbios_tests.cpp
 * @brief Unit tests for SYSINFO's SMBIOS decoding, on a table made by hand.
 */

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "smbios.h"

namespace
{

/** Builds a table: each structure its formatted area, then its strings. */
struct Table
{
    std::vector<uint8_t> bytes;

    void add(std::vector<uint8_t> area, std::vector<std::string> strings)
    {
        bytes.insert(bytes.end(), area.begin(), area.end());

        for(auto &s : strings)
        {
            bytes.insert(bytes.end(), s.begin(), s.end());
            bytes.push_back(0);
        }

        if(strings.empty()) bytes.push_back(0);

        bytes.push_back(0);
    }
};

std::string text_of(const doc &d)
{
    doc_lines   lines;
    std::string out;

    doc_layout(&d, 100, &lines);

    for(size_t i = 0; i < lines.count; i++) out += std::string(lines.lines[i].text) + "\n";

    doc_lines_free(&lines);
    return out;
}

Table sample()
{
    Table t;

    // BIOS: vendor 1, version 2, segment F000, date 3, 64 KB, characteristics PCI and selectable boot, UEFI.
    t.add({0, 0x18, 0, 0, 1, 2, 0x00, 0xF0, 3, 0, 0x80, 0x00, 0x01, 0, 0, 0, 0, 0, 0x01, 0x08, 1, 16, 0xFF, 0xFF},
          {"SeaBIOS", "1.16.3", "04/01/2014"});

    // System, with a UUID, product and manufacturer.
    t.add({1,    0x1B, 1,    0,    1,    2,    3,    0,    0x33, 0x22, 0x11, 0x00, 0x55, 0x44,
           0x77, 0x66, 0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF, 6,    0,    0},
          {"QEMU", "Standard PC (Q35 + ICH9, 2009)", "pc-q35-9.0"});

    // Memory device: 8 GB DDR4 DIMM at 3200 MT/s.
    std::vector<uint8_t> memory(0x28, 0);
    memory[0]    = 17;
    memory[1]    = 0x28;
    memory[2]    = 2;
    memory[8]    = 72;  // Total width.
    memory[0x0A] = 64;  // Data width.
    memory[0x0C] = 0x00;
    memory[0x0D] = 0x20;  // 0x2000 MB.
    memory[0x0E] = 0x09;  // DIMM.
    memory[0x10] = 1;     // "DIMM 0".
    memory[0x12] = 0x1A;  // DDR4.
    memory[0x15] = 0x80;
    memory[0x16] = 0x0C;  // 3200.
    memory[0x17] = 2;     // "Kingston".
    t.add(memory, {"DIMM 0", "Kingston"});

    // An OEM structure, shown as its bytes.
    t.add({0x80, 6, 3, 0, 0xAB, 0xCD}, {});
    t.add({127, 4, 4, 0}, {});
    return t;
}

}  // namespace

TEST(SysinfoSmbios, WalksAndFinds)
{
    Table            t = sample();
    smbios_table     table{t.bytes.data(), t.bytes.size(), 3, 0};
    smbios_structure s;
    size_t           at = 0;
    std::vector<int> types;

    while(smbios_next(&table, &s, &at)) types.push_back(s.type);

    EXPECT_EQ(types, (std::vector<int>{0, 1, 17, 0x80})) << "the end-of-table structure ends the walk";

    ASSERT_TRUE(smbios_find(&table, 1, &s));
    EXPECT_STREQ(smbios_string(&s, 1), "QEMU");
    EXPECT_STREQ(smbios_string(&s, 3), "pc-q35-9.0");
    EXPECT_STREQ(smbios_string(&s, 4), "") << "no fourth string";
    EXPECT_STREQ(smbios_string(&s, 0), "");
    EXPECT_FALSE(smbios_find(&table, 22, &s));
}

TEST(SysinfoSmbios, Decodes)
{
    Table            t = sample();
    smbios_table     table{t.bytes.data(), t.bytes.size(), 3, 0};
    smbios_structure s;
    size_t           at = 0;
    doc              d;

    doc_init(&d);

    while(smbios_next(&table, &s, &at)) smbios_decode(&table, &s, &d);

    std::string text = text_of(d);

    EXPECT_NE(text.find("BIOS Information (type 0, handle 0000)"), std::string::npos) << text;
    EXPECT_NE(text.find("SeaBIOS"), std::string::npos);
    EXPECT_NE(text.find("ROM size"), std::string::npos);
    EXPECT_NE(text.find("64 KB"), std::string::npos);
    EXPECT_NE(text.find("PCI"), std::string::npos);
    EXPECT_NE(text.find("Selectable boot"), std::string::npos);
    EXPECT_NE(text.find("UEFI"), std::string::npos);
    EXPECT_NE(text.find("Firmware release  1.16"), std::string::npos) << text;
    EXPECT_NE(text.find("Standard PC (Q35 + ICH9, 2009)"), std::string::npos);
    EXPECT_NE(text.find("00112233-4455-6677-8899-AABBCCDDEEFF"), std::string::npos) << "little-endian fields from 2.6";
    EXPECT_NE(text.find("Power Switch"), std::string::npos);
    EXPECT_NE(text.find("8 GB"), std::string::npos) << text;
    EXPECT_NE(text.find("DDR4"), std::string::npos);
    EXPECT_NE(text.find("DIMM 0"), std::string::npos);
    EXPECT_NE(text.find("3200 MT/s"), std::string::npos);
    EXPECT_NE(text.find("64 bits, 72 with error correction"), std::string::npos);
    EXPECT_NE(text.find("Kingston"), std::string::npos);
    EXPECT_NE(text.find("OEM-specific (type 128"), std::string::npos);
    EXPECT_NE(text.find("80 06 03 00 AB CD"), std::string::npos) << "unknown structures as their bytes";
    doc_free(&d);
}

TEST(SysinfoSmbios, BrokenTablesEnd)
{
    // A structure that says it is longer than the table.
    std::vector<uint8_t> bytes = {1, 0x40, 0, 0, 1, 0, 0};
    smbios_table         table{bytes.data(), bytes.size(), 3, 0};
    smbios_structure     s;
    size_t               at = 0;

    EXPECT_FALSE(smbios_next(&table, &s, &at));

    // A length below the header's.
    bytes = {1, 2, 0, 0, 0, 0};
    table = {bytes.data(), bytes.size(), 3, 0};
    at    = 0;
    EXPECT_FALSE(smbios_next(&table, &s, &at));
}