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
 * @file btrtl_tests.cpp
 * @brief Tests of BTRTL.SYS's firmware files (D377): Realtek's chips, the formats and project IDs of linux-firmware's
 * rtl_bt files, the patch cut for a ROM version from files of both formats, and the download's fragments.
 */

#include <gtest/gtest.h>

#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "btrtl/fw.h"

namespace
{

std::vector<uint8_t> read_file(const std::string &name)
{
    std::ifstream file(std::string(RTL_BT_DIR) + "/" + name, std::ios::binary);

    return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

long patch(const std::vector<uint8_t> &file, uint8_t rom, std::vector<uint8_t> &out, uint8_t key = 0)
{
    uint16_t     subversion = 0;
    btrtl_format format     = btrtl_file_format(file.data(), file.size(), &subversion);

    out.assign(file.size(), 0);

    long length = btrtl_build_patch(file.data(), file.size(), format, rom, key, out.data(), out.size());

    if(length > 0) out.resize(size_t(length));

    return length;
}

}  // namespace

TEST(BtrtlChips, ReadLocalVersionNamesThem)
{
    const btrtl_chip *chip = btrtl_find_chip(0x8761, 0x000B, 0x0A);

    ASSERT_NE(chip, nullptr);
    EXPECT_STREQ(chip->name, "rtl8761bu");
    EXPECT_STREQ(chip->suffix, "_fw.bin");

    chip = btrtl_find_chip(0x8852, 0x000C, 0x0C);
    ASSERT_NE(chip, nullptr);
    EXPECT_STREQ(chip->name, "rtl8852cu");
    EXPECT_STREQ(chip->suffix, "_fw_v2.bin");

    chip = btrtl_find_chip(0x8723, 0x000D, 0x08);
    ASSERT_NE(chip, nullptr);
    EXPECT_TRUE(chip->flags & BTRTL_CHIP_CONFIG);

    // A patched chip's subversion is no ROM's.
    EXPECT_EQ(btrtl_find_chip(0xD922, 0x000B, 0x0A), nullptr);
}

TEST(BtrtlFiles, TheFormatAndProjectAreRead)
{
    struct
    {
        const char  *file;
        btrtl_format format;
        uint16_t     subversion;
    } files[] = {
        {    "rtl8723d_fw.bin", BTRTL_FORMAT_V1, 0x8723},
        {   "rtl8761bu_fw.bin", BTRTL_FORMAT_V1, 0x8761},
        {    "rtl8821c_fw.bin", BTRTL_FORMAT_V1, 0x8821},
        {   "rtl8822cu_fw.bin", BTRTL_FORMAT_V2, 0x8822},
        {   "rtl8851bu_fw.bin", BTRTL_FORMAT_V2, 0x8851},
        {   "rtl8852au_fw.bin", BTRTL_FORMAT_V2, 0x8852},
        {   "rtl8852bu_fw.bin", BTRTL_FORMAT_V2, 0x8852},
        {"rtl8852cu_fw_v2.bin", BTRTL_FORMAT_V2, 0x8852},
    };

    for(const auto &f : files)
    {
        std::vector<uint8_t> data       = read_file(f.file);
        uint16_t             subversion = 0;

        ASSERT_GT(data.size(), 100u) << f.file;
        EXPECT_EQ(btrtl_file_format(data.data(), data.size(), &subversion), f.format) << f.file;
        EXPECT_EQ(subversion, f.subversion) << f.file;
    }

    // A config file, and a patch whose extension's signature is cut, are no patches.
    std::vector<uint8_t> config = read_file("rtl8761bu_config.bin");
    std::vector<uint8_t> cut    = read_file("rtl8761bu_fw.bin");
    uint16_t             subversion;

    cut.pop_back();
    EXPECT_EQ(btrtl_file_format(config.data(), config.size(), &subversion), BTRTL_FORMAT_UNKNOWN);
    EXPECT_EQ(btrtl_file_format(cut.data(), cut.size(), &subversion), BTRTL_FORMAT_UNKNOWN);
}

TEST(BtrtlPatch, TheFirstFormatsPatchEndsWithTheFilesVersion)
{
    std::vector<uint8_t> file = read_file("rtl8761bu_fw.bin");
    std::vector<uint8_t> out;

    // The 8761BU's file has patches for ROM versions 0 and 1: 14048 bytes at 48, and 30204 at 14208.
    ASSERT_EQ(patch(file, 1, out), 30204);
    EXPECT_EQ(std::vector<uint8_t>(out.begin(), out.end() - 4),
              std::vector<uint8_t>(file.begin() + 14208, file.begin() + 14208 + 30200));
    EXPECT_EQ(std::vector<uint8_t>(out.end() - 4, out.end()),
              std::vector<uint8_t>(file.begin() + 8, file.begin() + 12));

    ASSERT_EQ(patch(file, 0, out), 14048);
    EXPECT_EQ(out[0], file[48]);
    EXPECT_EQ(patch(file, 2, out), BTRTL_E_NO_ROM);
}

TEST(BtrtlPatch, TheSecondFormatsPatchIsItsRomsSubsections)
{
    std::vector<uint8_t> file = read_file("rtl8852bu_fw.bin");
    std::vector<uint8_t> out;

    // Its snippets: 67133 bytes for ROM version 0, 62533 for 1, each after its subsection's header of 8 bytes.
    ASSERT_EQ(patch(file, 0, out), 67133);
    EXPECT_EQ(std::vector<uint8_t>(out.begin(), out.begin() + 16),
              std::vector<uint8_t>(file.begin() + 40, file.begin() + 56));
    ASSERT_EQ(patch(file, 1, out), 62533);
    EXPECT_EQ(std::vector<uint8_t>(out.begin(), out.begin() + 16),
              std::vector<uint8_t>(file.begin() + 40 + 67133 + 8, file.begin() + 40 + 67133 + 24));
    EXPECT_EQ(patch(file, 2, out), BTRTL_E_NO_ROM);

    std::vector<uint8_t> cu = read_file("rtl8822cu_fw.bin");

    EXPECT_EQ(patch(cu, 3, out), 37268);
    EXPECT_EQ(patch(cu, 0, out), BTRTL_E_NO_ROM);
}

TEST(BtrtlDownload, FragmentsAreIndexedAndTheLastMarked)
{
    uint8_t index, bytes;
    size_t  offset;

    // 600 bytes: 252, 252 and 96.
    ASSERT_TRUE(btrtl_fragment(600, 0, &index, &offset, &bytes));
    EXPECT_EQ(index, 0);
    EXPECT_EQ(bytes, 252);
    ASSERT_TRUE(btrtl_fragment(600, 2, &index, &offset, &bytes));
    EXPECT_EQ(index, 0x82);
    EXPECT_EQ(offset, 504u);
    EXPECT_EQ(bytes, 96);
    EXPECT_FALSE(btrtl_fragment(600, 3, &index, &offset, &bytes));

    // An exact multiple ends with a whole fragment; past 7Fh the index starts again from 1.
    ASSERT_TRUE(btrtl_fragment(504, 1, &index, &offset, &bytes));
    EXPECT_EQ(index, 0x81);
    EXPECT_EQ(bytes, 252);

    size_t long_patch = 300 * 252;

    ASSERT_TRUE(btrtl_fragment(long_patch, 0x7F, &index, &offset, &bytes));
    EXPECT_EQ(index, 0x7F);
    ASSERT_TRUE(btrtl_fragment(long_patch, 0x80, &index, &offset, &bytes));
    EXPECT_EQ(index, 1);
    ASSERT_TRUE(btrtl_fragment(long_patch, 0xFF, &index, &offset, &bytes));
    EXPECT_EQ(index, 1);
}