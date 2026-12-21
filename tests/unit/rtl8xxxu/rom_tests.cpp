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
 * @brief Tests of RTL8XXXU.SYS's chip identification, EFUSE decoding, firmware files, transmit power and the choice of
 * its MAC, baseband and RF programs, for the RTL8188C, RTL8192C and RTL8188E.
 */

#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <map>
#include <vector>

#include "rtl8xxxu.h"

extern "C"
{
#include "tables.h"
}

namespace
{

/// The chips the USB IDs of an RTL8188C or RTL8192C tell.
constexpr uint32_t USB_92C = RTL8XXXU_CHIP_92C | RTL8XXXU_CHIP_88C;

TEST(Rtl8xxxuIdentify, Rtl8188cOfTsmc)
{
    uint32_t chip = 0;
    uint8_t  cut  = 0xFF;

    ASSERT_TRUE(rtl8xxxu_identify(USB_92C, 0x00001000, 0, &chip, &cut));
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

    ASSERT_TRUE(rtl8xxxu_identify(USB_92C, R92C_SYS_CFG_VENDOR_UMC, 0, &chip, &cut));
    EXPECT_EQ(chip, uint32_t(RTL8XXXU_CHIP_88C | RTL8XXXU_CHIP_UMC | RTL8XXXU_CHIP_UMC_A_CUT));
    EXPECT_EQ(cut, 0);

    ASSERT_TRUE(rtl8xxxu_identify(USB_92C, R92C_SYS_CFG_VENDOR_UMC | 0x1000, 0, &chip, &cut));
    EXPECT_EQ(chip, uint32_t(RTL8XXXU_CHIP_88C | RTL8XXXU_CHIP_UMC));
    EXPECT_EQ(cut, 1);
}

TEST(Rtl8xxxuIdentify, Rtl8192c)
{
    uint32_t chip = 0;
    uint8_t  cut  = 0;

    ASSERT_TRUE(rtl8xxxu_identify(USB_92C, R92C_SYS_CFG_TYPE_92C, 0, &chip, &cut));
    EXPECT_EQ(chip, uint32_t(RTL8XXXU_CHIP_92C));
    EXPECT_EQ(rtl8xxxu_tx_chains(chip), 2u);
    EXPECT_EQ(rtl8xxxu_rx_chains(chip), 2u);
    EXPECT_STREQ(rtl8xxxu_chip_name(chip, R92C_BOARD_TYPE_DONGLE), "8192CU");

    // Bonded with one transmit chain.
    ASSERT_TRUE(rtl8xxxu_identify(USB_92C, R92C_SYS_CFG_TYPE_92C, 1u << 22, &chip, &cut));
    EXPECT_EQ(chip, uint32_t(RTL8XXXU_CHIP_92C | RTL8XXXU_CHIP_92C_1T2R));
    EXPECT_EQ(rtl8xxxu_tx_chains(chip), 1u);
    EXPECT_EQ(rtl8xxxu_rx_chains(chip), 2u);
}

TEST(Rtl8xxxuIdentify, TestChipIsRefused)
{
    uint32_t chip = 0;
    uint8_t  cut  = 0;

    EXPECT_FALSE(rtl8xxxu_identify(USB_92C, R92C_SYS_CFG_TRP_VAUX_EN, 0, &chip, &cut));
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
    unsigned used    = rtl8xxxu_efuse_decode(Efuse::read, &e, (uint8_t *)&rom, sizeof(rom), RTL8XXXU_EFUSE_92C, false);
    const uint8_t *b = (const uint8_t *)&rom;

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

    rtl8xxxu_efuse_decode(Efuse::read, &e, (uint8_t *)&rom, sizeof(rom), RTL8XXXU_EFUSE_92C, false);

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
    unsigned used = rtl8xxxu_efuse_decode(Efuse::read, &e, (uint8_t *)&rom, sizeof(rom), RTL8XXXU_EFUSE_92C, false);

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

    rtl8xxxu_tx_power(&rom, RTL8XXXU_CHIP_88C, R92C_BOARD_TYPE_DONGLE, 0, 0, 1, false, power);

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
    rtl8xxxu_tx_power(&rom, RTL8XXXU_CHIP_88C, R92C_BOARD_TYPE_DONGLE, 1, 0, 11, false, power);
    EXPECT_EQ(power[0], 0x10);  // CCK has no table's power but with regulatory 0.
    EXPECT_EQ(power[4], 0x04 + 0x10);
    EXPECT_EQ(power[12], 0x10);

    // Regulatory 2: the ROM's power alone.
    rtl8xxxu_tx_power(&rom, RTL8XXXU_CHIP_88C, R92C_BOARD_TYPE_DONGLE, 2, 0, 11, false, power);
    EXPECT_EQ(power[4], 0x10);

    // At 20 MHz the MCS take HT20's difference; at 40 MHz, HT40's power, and with regulatory 1 no table's power.
    rom.ht20_tx_pwr_diff[2] = 0x03;
    rtl8xxxu_tx_power(&rom, RTL8XXXU_CHIP_88C, R92C_BOARD_TYPE_DONGLE, 2, 0, 11, false, power);
    EXPECT_EQ(power[12], 0x13);
    rtl8xxxu_tx_power(&rom, RTL8XXXU_CHIP_88C, R92C_BOARD_TYPE_DONGLE, 2, 0, 11, true, power);
    EXPECT_EQ(power[12], 0x10);
    rtl8xxxu_tx_power(&rom, RTL8XXXU_CHIP_88C, R92C_BOARD_TYPE_DONGLE, 1, 0, 11, true, power);
    EXPECT_EQ(power[4], 0x10);

    // The RTL8188RU's own table.
    rtl8xxxu_tx_power(&rom, RTL8XXXU_CHIP_88C, R92C_BOARD_TYPE_HIGHPA, 0, 0, 1, false, power);
    EXPECT_EQ(power[4], 0x08);

    // No more than 0x3F.
    rom.cck_tx_pwr[0][0] = 0x50;
    rtl8xxxu_tx_power(&rom, RTL8XXXU_CHIP_88C, R92C_BOARD_TYPE_DONGLE, 0, 0, 1, false, power);
    EXPECT_EQ(power[0], 0x3F);
}

TEST(Rtl8xxxuIdentify88e, ToldByItsUsbIds)
{
    uint32_t chip = 0;
    uint8_t  cut  = 0xFF;

    // Its registers do not tell it: even SYS_CFG's test chip bit is not read, as OpenBSD reads none.
    ASSERT_TRUE(rtl8xxxu_identify(RTL8XXXU_CHIP_88E, 0x0000B000 | R92C_SYS_CFG_TRP_VAUX_EN, 0, &chip, &cut));
    EXPECT_EQ(chip, uint32_t(RTL8XXXU_CHIP_88E));
    EXPECT_EQ(cut, 0x0B);
    EXPECT_EQ(rtl8xxxu_tx_chains(chip), 1u);
    EXPECT_EQ(rtl8xxxu_rx_chains(chip), 1u);
    EXPECT_STREQ(rtl8xxxu_chip_name(chip, R92C_BOARD_TYPE_DONGLE), "8188EU");
    EXPECT_STREQ(rtl8xxxu_firmware_file(chip, cut), "FIRMWARE\\rtlwifi\\rtl8188eufw.bin");
    EXPECT_NE(rtl8xxxu_firmware_file(chip, 0), rtl8xxxu_firmware_fallback);
}

/** linux-firmware's rtl8188eufw.bin, as DOS64 installs it: version 28.0, as WHENCE says, the RTL8188E's. */
TEST(Rtl8xxxuFirmware88e, LinuxFirmwareFile)
{
    std::string path = std::string(RTLWIFI_DIR) + "/rtl8188eufw.bin";
    FILE       *f    = std::fopen(path.c_str(), "rb");

    ASSERT_NE(f, nullptr) << path;

    std::vector<uint8_t> data(65536);
    size_t               n = std::fread(data.data(), 1, data.size(), f);

    std::fclose(f);

    rtl8xxxu_firmware fw;

    ASSERT_TRUE(rtl8xxxu_firmware_parse(data.data(), n, &fw));
    EXPECT_TRUE(fw.header);
    EXPECT_EQ(fw.signature, 0x88E1);
    EXPECT_EQ(fw.version, 28);
    EXPECT_EQ(fw.subversion, 0);
    EXPECT_EQ(fw.length, n - 32);
    EXPECT_EQ(n, 15262u);
}

/** An RTL8188E's EFUSE: blocks past the 16th need its extended headers. */
TEST(Rtl8xxxuEfuse88e, ExtendedHeadersPlaceTheirWords)
{
    Efuse e;

    e.bytes = {// Block 0, its first word: the ROM's ID.
               0x0E, 0x29, 0x81,
               // An extended header of a block of no word, skipped.
               0x0F, 0x0F,
               // Block 2, every word: the CCK power of groups 0 to 5, HT40's of groups 0 and 1.
               0x20, 0x2A, 0x2B, 0x2C, 0x2D, 0x2E, 0x2F, 0x24, 0x25,
               // Block 3, its first two words: HT40's of groups 2 to 4, the differences.
               0x3C, 0x26, 0x27, 0x28, 0xF2,
               // Block 23 (7 here, 2 in the next byte), its first word: the channel plan and the crystal (0xB8, 0xB9).
               0xEF, 0x2E, 0x01, 0x22,
               // Block 24 (0, 3), its first word: rf_board_opt at 0xC1, regulatory 1.
               0x0F, 0x3E, 0x00, 0x01,
               // Block 26 (2, 3), its last word: 0xD6 and 0xD7, the address's first byte.
               0x4F, 0x37, 0xAA, 0x00,
               // Block 27 (3, 3), its first three words: 0xD8 to 0xDD, the address's other five, and a reserved byte.
               0x6F, 0x38, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0xFF};

    struct r88e_rom rom;
    unsigned used = rtl8xxxu_efuse_decode(Efuse::read, &e, (uint8_t *)&rom, sizeof(rom), RTL8XXXU_EFUSE_88E, true);

    EXPECT_EQ(used, unsigned(e.bytes.size() - 1));
    EXPECT_EQ(rom.id, 0x8129);
    EXPECT_EQ(rom.txpwr.cck_tx_pwr[0], 0x2A);
    EXPECT_EQ(rom.txpwr.cck_tx_pwr[5], 0x2F);
    EXPECT_EQ(rom.txpwr.ht40_tx_pwr[0], 0x24);
    EXPECT_EQ(rom.txpwr.ht40_tx_pwr[4], 0x28);
    EXPECT_EQ(rom.txpwr.ht20_ofdm_tx_pwr_diff, 0xF2);
    EXPECT_EQ(rom.channel_plan, 0x01);
    EXPECT_EQ(rom.xtal, 0x22);
    EXPECT_EQ(rom.rf_board_opt, 0x01);
    EXPECT_EQ(rtl8xxxu_r88e_regulatory(&rom), 1);

    const uint8_t mac[6] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55};

    EXPECT_EQ(std::memcmp(rom.macaddr, mac, 6), 0);
    EXPECT_EQ(rom.reserved7[0], 0x66);
    EXPECT_EQ(rom.vid, 0xFFFF);  // Left out: what no header gives stays 0xFF.

    // Without extended headers, as the RTL8188C reads, 0x0F is block 0 of no word, and the next bytes headers.
    struct r88e_rom plain;

    rtl8xxxu_efuse_decode(Efuse::read, &e, (uint8_t *)&plain, sizeof(plain), RTL8XXXU_EFUSE_88E, false);
    EXPECT_NE(std::memcmp(plain.macaddr, mac, 6), 0);
}

TEST(Rtl8xxxuEfuse88e, StopsAt256Bytes)
{
    Efuse e;

    e.bytes.assign(600, 0x00);

    struct r88e_rom rom;
    unsigned used = rtl8xxxu_efuse_decode(Efuse::read, &e, (uint8_t *)&rom, sizeof(rom), RTL8XXXU_EFUSE_88E, true);

    EXPECT_GE(used, 256u);
    EXPECT_LT(used, 256u + 9);

    // Extended headers whose blocks are past the ROM image are read but placed nowhere.
    e.bytes.assign(600, 0xFF);
    e.bytes[0] = 0xEF;
    e.bytes[1] = 0xF0;  // Block 127.
    std::memset(e.bytes.data() + 2, 0x5A, 8);
    used = rtl8xxxu_efuse_decode(Efuse::read, &e, (uint8_t *)&rom, sizeof(rom), RTL8XXXU_EFUSE_88E, true);
    EXPECT_EQ(used, 10u);

    const uint8_t *b = (const uint8_t *)&rom;

    for(size_t i = 0; i < sizeof(rom); i++) ASSERT_EQ(b[i], 0xFF) << i;
}

/** A ROM of the RTL8188E with the given powers of its groups and differences. */
struct r88e_rom r88e_powers(uint8_t diff)
{
    struct r88e_rom rom;

    std::memset(&rom, 0xFF, sizeof(rom));

    for(int g = 0; g < 6; g++) rom.txpwr.cck_tx_pwr[g] = uint8_t(0x20 + g);

    for(int g = 0; g < 5; g++) rom.txpwr.ht40_tx_pwr[g] = uint8_t(0x18 + g);

    rom.txpwr.ht20_ofdm_tx_pwr_diff = diff;
    return rom;
}

TEST(Rtl8xxxuTxPower88e, GroupsAndDifferences)
{
    // HT20's difference -1 (0xF), OFDM's +2.
    struct r88e_rom rom = r88e_powers(0xF2);
    uint16_t        power[RTL8XXXU_POWER_COUNT];

    // Channel 1, group 0: CCK's 2 Mbit/s 9 less.
    rtl8xxxu_r88e_tx_power(&rom, 1, false, power);
    EXPECT_EQ(power[0], 0x20);
    EXPECT_EQ(power[1], 0x20 - 9);
    EXPECT_EQ(power[2], 0x20);
    EXPECT_EQ(power[3], 0x20);

    for(int i = 4; i <= 11; i++) EXPECT_EQ(power[i], 0x18 + 2) << i;

    for(int i = 12; i < 20; i++) EXPECT_EQ(power[i], 0x18 - 1) << i;

    // One stream: no power for MCS 8 to 15.
    for(int i = 20; i < RTL8XXXU_POWER_COUNT; i++) EXPECT_EQ(power[i], 0) << i;

    // At 40 MHz, the MCS take HT40's power, without HT20's difference.
    rtl8xxxu_r88e_tx_power(&rom, 1, true, power);

    for(int i = 12; i < 20; i++) EXPECT_EQ(power[i], 0x18) << i;

    EXPECT_EQ(power[4], 0x18 + 2);

    // The groups: channels 3 to 5, 6 to 8, 9 to 11, 12 and 13, and 14, which takes the group before's HT40.
    const struct
    {
        unsigned channel, group;
    } groups[] = {
        { 2, 0},
        { 3, 1},
        { 5, 1},
        { 6, 2},
        { 8, 2},
        { 9, 3},
        {11, 3},
        {12, 4},
        {13, 4},
        {14, 5}
    };

    for(const auto &g : groups)
    {
        rtl8xxxu_r88e_tx_power(&rom, g.channel, false, power);
        EXPECT_EQ(power[0], 0x20 + g.group) << g.channel;
        EXPECT_EQ(power[4], 0x18 + (g.group == 5 ? 4 : g.group) + 2) << g.channel;
    }
}

TEST(Rtl8xxxuTxPower88e, Limits)
{
    // OFDM's difference -8 (0x8), HT20's +7.
    struct r88e_rom rom = r88e_powers(0x78);
    uint16_t        power[RTL8XXXU_POWER_COUNT];

    rom.txpwr.cck_tx_pwr[0]  = 5;
    rom.txpwr.ht40_tx_pwr[0] = 0x3C;

    rtl8xxxu_r88e_tx_power(&rom, 1, false, power);

    // CCK's 2 Mbit/s below 0 is the most, as rtwn's arithmetic makes it.
    EXPECT_EQ(power[0], 5);
    EXPECT_EQ(power[1], 0x3F);
    EXPECT_EQ(power[4], 0x3C - 8);
    EXPECT_EQ(power[12], 0x3F);
}

TEST(Rtl8xxxuTables, ChoiceByChip)
{
    size_t count = 0;

    // The RTL8188E's programs, whatever the board.
    const rtl8xxxu_mac_value *mac = rtl8xxxu_mac_program(RTL8XXXU_CHIP_88E, &count);

    EXPECT_EQ(mac, rtl8188eu_mac);
    EXPECT_EQ(count, 91u);
    EXPECT_EQ(mac[0].reg, 0x026);
    EXPECT_EQ(mac[0].val, 0x41);
    EXPECT_EQ(mac[count - 1].reg, 0x70B);

    for(uint8_t board : {R92C_BOARD_TYPE_DONGLE, R92C_BOARD_TYPE_HIGHPA, R92C_BOARD_TYPE_MINICARD})
    {
        EXPECT_EQ(rtl8xxxu_bb_program(RTL8XXXU_CHIP_88E, board), &rtl8188eu_bb_prog);
        EXPECT_EQ(rtl8xxxu_rf_program(RTL8XXXU_CHIP_88E, board), rtl8188eu_rf_prog);
    }

    const rtl8xxxu_bb_prog *bb = &rtl8188eu_bb_prog;

    EXPECT_EQ(bb->count, 192u);
    EXPECT_EQ(bb->regs[0], 0x800);
    EXPECT_EQ(bb->vals[0], 0x80040000u);
    EXPECT_EQ(bb->regs[bb->count - 1], 0xF00);
    EXPECT_EQ(bb->vals[bb->count - 1], 0x00000300u);
    EXPECT_EQ(bb->agccount, 128u);
    EXPECT_EQ(bb->agcvals[0], 0xFB000001u);
    EXPECT_EQ(bb->agcvals[bb->agccount - 1], 0x407F0001u);

    const rtl8xxxu_rf_prog *rf = rtl8188eu_rf_prog;

    EXPECT_EQ(rf->count, 95u);
    EXPECT_EQ(rf->regs[0], 0x00);
    EXPECT_EQ(rf->vals[0], 0x30000u);
    EXPECT_EQ(rf->regs[rf->count - 1], 0x00);
    EXPECT_EQ(rf->vals[rf->count - 1], 0x33E60u);

    // The RTL8188C's and RTL8192C's, by the board.
    EXPECT_EQ(rtl8xxxu_mac_program(RTL8XXXU_CHIP_88C, &count), rtl8192cu_mac);
    EXPECT_EQ(count, rtl8192cu_mac_count);
    EXPECT_EQ(rtl8xxxu_mac_program(RTL8XXXU_CHIP_92C, &count), rtl8192cu_mac);
    EXPECT_EQ(rtl8xxxu_bb_program(RTL8XXXU_CHIP_88C, R92C_BOARD_TYPE_DONGLE), &rtl8188cu_bb_prog);
    EXPECT_EQ(rtl8xxxu_bb_program(RTL8XXXU_CHIP_88C, R92C_BOARD_TYPE_HIGHPA), &rtl8188ru_bb_prog);
    EXPECT_EQ(rtl8xxxu_bb_program(RTL8XXXU_CHIP_88C, R92C_BOARD_TYPE_MINICARD), &rtl8188ce_bb_prog);
    EXPECT_EQ(rtl8xxxu_bb_program(RTL8XXXU_CHIP_92C, R92C_BOARD_TYPE_DONGLE), &rtl8192cu_bb_prog);
    EXPECT_EQ(rtl8xxxu_bb_program(RTL8XXXU_CHIP_92C, R92C_BOARD_TYPE_MINICARD), &rtl8192ce_bb_prog);
    EXPECT_EQ(rtl8xxxu_rf_program(RTL8XXXU_CHIP_88C, R92C_BOARD_TYPE_DONGLE), rtl8188cu_rf_prog);
    EXPECT_EQ(rtl8xxxu_rf_program(RTL8XXXU_CHIP_88C, R92C_BOARD_TYPE_HIGHPA), rtl8188ru_rf_prog);
    EXPECT_EQ(rtl8xxxu_rf_program(RTL8XXXU_CHIP_88C, R92C_BOARD_TYPE_MINICARD), rtl8188ce_rf_prog);
    EXPECT_EQ(rtl8xxxu_rf_program(RTL8XXXU_CHIP_92C, R92C_BOARD_TYPE_DONGLE), rtl8192ce_rf_prog);
}

}  // namespace