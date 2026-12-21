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
 * @file rom_tests.cpp
 * @brief Tests of RTL8XXXU.SYS's chip identification, EFUSE decoding, firmware files and transmit power.
 */

#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <map>
#include <vector>

#include "rtl8xxxu.h"

namespace
{

TEST(Rtl8xxxuIdentify, Rtl8188cOfTsmc)
{
    uint32_t chip = 0;
    uint8_t  cut  = 0xFF;

    ASSERT_TRUE(rtl8xxxu_identify(0x00001000, 0, &chip, &cut));
    EXPECT_EQ(chip, uint32_t(RTL8XXXU_CHIP_88C));
    EXPECT_EQ(cut, 1);
    EXPECT_EQ(rtl8xxxu_tx_chains(chip), 1u);
    EXPECT_EQ(rtl8xxxu_rx_chains(chip), 1u);
    EXPECT_STREQ(rtl8xxxu_chip_name(chip, R92C_BOARD_TYPE_DONGLE), "8188CUS");
    EXPECT_STREQ(rtl8xxxu_chip_name(chip, R92C_BOARD_TYPE_HIGHPA), "8188RU");
    EXPECT_STREQ(rtl8xxxu_chip_name(chip, R92C_BOARD_TYPE_MINICARD), "8188CE-VAU");
}

TEST(Rtl8xxxuIdentify, UmcACut)
{
    uint32_t chip = 0;
    uint8_t  cut  = 0xFF;

    ASSERT_TRUE(rtl8xxxu_identify(R92C_SYS_CFG_VENDOR_UMC, 0, &chip, &cut));
    EXPECT_EQ(chip, uint32_t(RTL8XXXU_CHIP_88C | RTL8XXXU_CHIP_UMC | RTL8XXXU_CHIP_UMC_A_CUT));
    EXPECT_EQ(cut, 0);

    ASSERT_TRUE(rtl8xxxu_identify(R92C_SYS_CFG_VENDOR_UMC | 0x1000, 0, &chip, &cut));
    EXPECT_EQ(chip, uint32_t(RTL8XXXU_CHIP_88C | RTL8XXXU_CHIP_UMC));
    EXPECT_EQ(cut, 1);
}

TEST(Rtl8xxxuIdentify, Rtl8192c)
{
    uint32_t chip = 0;
    uint8_t  cut  = 0;

    ASSERT_TRUE(rtl8xxxu_identify(R92C_SYS_CFG_TYPE_92C, 0, &chip, &cut));
    EXPECT_EQ(chip, uint32_t(RTL8XXXU_CHIP_92C));
    EXPECT_EQ(rtl8xxxu_tx_chains(chip), 2u);
    EXPECT_EQ(rtl8xxxu_rx_chains(chip), 2u);
    EXPECT_STREQ(rtl8xxxu_chip_name(chip, R92C_BOARD_TYPE_DONGLE), "8192CU");

    // Bonded with one transmit chain.
    ASSERT_TRUE(rtl8xxxu_identify(R92C_SYS_CFG_TYPE_92C, 1u << 22, &chip, &cut));
    EXPECT_EQ(chip, uint32_t(RTL8XXXU_CHIP_92C | RTL8XXXU_CHIP_92C_1T2R));
    EXPECT_EQ(rtl8xxxu_tx_chains(chip), 1u);
    EXPECT_EQ(rtl8xxxu_rx_chains(chip), 2u);
}

TEST(Rtl8xxxuIdentify, TestChipIsRefused)
{
    uint32_t chip = 0;
    uint8_t  cut  = 0;

    EXPECT_FALSE(rtl8xxxu_identify(R92C_SYS_CFG_TRP_VAUX_EN, 0, &chip, &cut));
}

TEST(Rtl8xxxuFirmware, FileByVendorAndCut)
{
    EXPECT_STREQ(rtl8xxxu_firmware_file(RTL8XXXU_CHIP_88C | RTL8XXXU_CHIP_UMC | RTL8XXXU_CHIP_UMC_A_CUT, 0),
                 "FIRMWARE\\rtlwifi\\rtl8192cufw_A.bin");
    EXPECT_STREQ(rtl8xxxu_firmware_file(RTL8XXXU_CHIP_88C | RTL8XXXU_CHIP_UMC, 1),
                 "FIRMWARE\\rtlwifi\\rtl8192cufw_B.bin");
    EXPECT_STREQ(rtl8xxxu_firmware_file(RTL8XXXU_CHIP_88C, 1), "FIRMWARE\\rtlwifi\\rtl8192cufw_TMSC.bin");
    EXPECT_STREQ(rtl8xxxu_firmware_file(RTL8XXXU_CHIP_88C | RTL8XXXU_CHIP_UMC, 2),
                 "FIRMWARE\\rtlwifi\\rtl8192cufw_TMSC.bin");

    // OpenBSD gives the A cut's firmware to the RTL8188C only.
    EXPECT_STREQ(rtl8xxxu_firmware_file(RTL8XXXU_CHIP_92C | RTL8XXXU_CHIP_UMC | RTL8XXXU_CHIP_UMC_A_CUT, 0),
                 "FIRMWARE\\rtlwifi\\rtl8192cufw_TMSC.bin");
    EXPECT_EQ(rtl8xxxu_firmware_file(RTL8XXXU_CHIP_92C, 0), rtl8xxxu_firmware_fallback);
}

TEST(Rtl8xxxuFirmware, HeaderIsSkipped)
{
    std::vector<uint8_t> image(64, 0xAA);

    image[0]  = 0xC1;
    image[1]  = 0x88;
    image[4]  = 88;
    image[5]  = 0;
    image[6]  = 2;
    image[7]  = 0;
    image[8]  = 0x12;
    image[9]  = 0x05;
    image[10] = 0x17;
    image[11] = 0x12;

    rtl8xxxu_firmware fw;

    ASSERT_TRUE(rtl8xxxu_firmware_parse(image.data(), image.size(), &fw));
    EXPECT_TRUE(fw.header);
    EXPECT_EQ(fw.signature, 0x88C1);
    EXPECT_EQ(fw.version, 88);
    EXPECT_EQ(fw.subversion, 2);
    EXPECT_EQ(fw.month, 0x12);
    EXPECT_EQ(fw.minute, 0x12);
    EXPECT_EQ(fw.code, image.data() + 32);
    EXPECT_EQ(fw.length, 32u);
}

TEST(Rtl8xxxuFirmware, WithoutHeaderAllIsProgram)
{
    std::vector<uint8_t> image(40, 0x02);
    rtl8xxxu_firmware    fw;

    ASSERT_TRUE(rtl8xxxu_firmware_parse(image.data(), image.size(), &fw));
    EXPECT_FALSE(fw.header);
    EXPECT_EQ(fw.code, image.data());
    EXPECT_EQ(fw.length, 40u);

    EXPECT_FALSE(rtl8xxxu_firmware_parse(image.data(), 31, &fw));

    // A header and nothing after it.
    image[0] = 0xC1;
    image[1] = 0x92;
    EXPECT_FALSE(rtl8xxxu_firmware_parse(image.data(), 32, &fw));
}

/** linux-firmware's files, as DOS64 installs them: each has a header, of version 88.2. */
TEST(Rtl8xxxuFirmware, LinuxFirmwareFiles)
{
    for(const char *name : {"rtl8192cufw_A.bin", "rtl8192cufw_B.bin", "rtl8192cufw_TMSC.bin"})
    {
        std::string path = std::string(RTLWIFI_DIR) + "/" + name;
        FILE       *f    = std::fopen(path.c_str(), "rb");

        ASSERT_NE(f, nullptr) << path;

        std::vector<uint8_t> data(65536);
        size_t               n = std::fread(data.data(), 1, data.size(), f);

        std::fclose(f);

        rtl8xxxu_firmware fw;

        ASSERT_TRUE(rtl8xxxu_firmware_parse(data.data(), n, &fw)) << name;
        EXPECT_TRUE(fw.header) << name;
        EXPECT_EQ(fw.signature >> 4, 0x88C) << name;
        EXPECT_EQ(fw.version, 88) << name;
        EXPECT_EQ(fw.subversion, 2) << name;
        EXPECT_EQ(fw.length, n - 32) << name;
        EXPECT_LE(fw.length, 4u * 4096u) << name;
    }
}

/** An EFUSE: its bytes, 0xFF past them. */
struct Efuse
{
    std::vector<uint8_t> bytes;
    unsigned             reads = 0;

    static uint8_t read(void *context, uint16_t address)
    {
        auto *e = static_cast<Efuse *>(context);

        e->reads++;
        return address < e->bytes.size() ? e->bytes[address] : 0xFF;
    }
};

TEST(Rtl8xxxuEfuse, HeadersPlaceTheirWords)
{
    Efuse e;

    // Offset 2 (bytes 16-23), every word; offset 1 (bytes 8-15), only the first word; offset 15, every word.
    e.bytes = {0x20, 1, 2, 3, 4, 5, 6, 7, 8, 0x1E, 0xA1, 0xA2, 0xF0, 0, 0x21, 0, 0, 0, 0, 0, 0x31, 0xFF};

    struct r92c_rom rom;
    unsigned        used = rtl8xxxu_efuse_decode(Efuse::read, &e, (uint8_t *)&rom, sizeof(rom));
    const uint8_t  *b    = (const uint8_t *)&rom;

    EXPECT_EQ(used, 21u);

    for(int i = 0; i < 8; i++) EXPECT_EQ(b[16 + i], i + 1);

    EXPECT_EQ(b[8], 0xA1);
    EXPECT_EQ(b[9], 0xA2);
    EXPECT_EQ(b[10], 0xFF);  // Left out: what no header gives stays 0xFF.
    EXPECT_EQ(b[0], 0xFF);

    // rf_opt1, byte 121: board type 1, the RTL8188RU's high-power amplifier; regulatory 1.
    EXPECT_EQ(rom.rf_opt1, 0x21);
    EXPECT_EQ(rtl8xxxu_board_type(&rom), R92C_BOARD_TYPE_HIGHPA);
    EXPECT_EQ(rtl8xxxu_regulatory(&rom), 1);
    EXPECT_EQ(rom.customer_id, 0x31);
}

TEST(Rtl8xxxuEfuse, AddressIsAt0x16)
{
    Efuse e;

    // Offset 2's last word is bytes 22-23; offset 3's first two words are bytes 24-27.
    e.bytes = {0x27, 0x00, 0x11, 0x3C, 0x22, 0x33, 0x44, 0xFF};

    struct r92c_rom rom;

    rtl8xxxu_efuse_decode(Efuse::read, &e, (uint8_t *)&rom, sizeof(rom));

    const uint8_t mac[6] = {0x00, 0x11, 0x22, 0x33, 0x44, 0xFF};

    EXPECT_EQ(rom.macaddr[0], mac[0]);
    EXPECT_EQ(rom.macaddr[1], mac[1]);
    EXPECT_EQ(rom.macaddr[2], mac[2]);
    EXPECT_EQ(rom.macaddr[3], mac[3]);
}

TEST(Rtl8xxxuEfuse, StopsAtTheEnd)
{
    Efuse e;

    // A header whose words run past the EFUSE: 0xFF is read, and the walk ends at 512 bytes.
    e.bytes.assign(600, 0x00);

    struct r92c_rom rom;
    unsigned        used = rtl8xxxu_efuse_decode(Efuse::read, &e, (uint8_t *)&rom, sizeof(rom));

    EXPECT_GE(used, 512u);
    EXPECT_LT(used, 512u + 9);
}

TEST(Rtl8xxxuTxPower, Rtl8188cuChannel1)
{
    struct r92c_rom rom;

    std::memset(&rom, 0, sizeof(rom));
    rom.cck_tx_pwr[0][0]     = 0x20;
    rom.ht40_1s_tx_pwr[0][0] = 0x24;
    rom.ofdm_tx_pwr_diff[0]  = 0x02;
    rom.ht20_tx_pwr_diff[0]  = 0x01;

    uint16_t power[RTL8XXXU_POWER_COUNT];

    rtl8xxxu_tx_power(&rom, RTL8XXXU_CHIP_88C, R92C_BOARD_TYPE_DONGLE, 0, 0, 1, power);

    // CCK: the table's 0, and the ROM's power.
    for(int i = 0; i <= 3; i++) EXPECT_EQ(power[i], 0x20) << i;

    // OFDM 6: the table's 0x0C, HT40's 0x24 and OFDM's 2.
    EXPECT_EQ(power[4], 0x0C + 0x24 + 2);
    EXPECT_EQ(power[11], 0x02 + 0x24 + 2);

    // MCS 0: the table's 0x0E, HT40's 0x24 and HT20's 1.
    EXPECT_EQ(power[12], 0x0E + 0x24 + 1);
    EXPECT_EQ(power[19], 0x02 + 0x24 + 1);
}

TEST(Rtl8xxxuTxPower, GroupsAndRegulatory)
{
    struct r92c_rom rom;

    std::memset(&rom, 0, sizeof(rom));
    rom.cck_tx_pwr[0][2]     = 0x10;
    rom.ht40_1s_tx_pwr[0][2] = 0x10;

    uint16_t power[RTL8XXXU_POWER_COUNT];

    // Channel 11 is in group 2; regulatory 1 takes the table's group 2.
    rtl8xxxu_tx_power(&rom, RTL8XXXU_CHIP_88C, R92C_BOARD_TYPE_DONGLE, 1, 0, 11, power);
    EXPECT_EQ(power[0], 0x10);  // CCK has no table's power but with regulatory 0.
    EXPECT_EQ(power[4], 0x04 + 0x10);
    EXPECT_EQ(power[12], 0x10);

    // Regulatory 2: the ROM's power alone.
    rtl8xxxu_tx_power(&rom, RTL8XXXU_CHIP_88C, R92C_BOARD_TYPE_DONGLE, 2, 0, 11, power);
    EXPECT_EQ(power[4], 0x10);

    // The RTL8188RU's own table.
    rtl8xxxu_tx_power(&rom, RTL8XXXU_CHIP_88C, R92C_BOARD_TYPE_HIGHPA, 0, 0, 1, power);
    EXPECT_EQ(power[4], 0x08);

    // No more than 0x3F.
    rom.cck_tx_pwr[0][0] = 0x50;
    rtl8xxxu_tx_power(&rom, RTL8XXXU_CHIP_88C, R92C_BOARD_TYPE_DONGLE, 0, 0, 1, power);
    EXPECT_EQ(power[0], 0x3F);
}

}  // namespace