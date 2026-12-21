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
 * @file chip_tests.cpp
 * @brief Tests of RTW88.SYS's chip logic: its identification, the EFUSE, the firmware's header, the power sequences,
 * and the TX FIFO's pages and queues.
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "rtw88.h"
#include "tables.h"

namespace
{

TEST(Rtw88Chip, IdentifiesTheCutAndThePaths)
{
    rtw88_chip c;

    // An RTL8821C, cut B, made in quantity, one path.
    rtw88_identify(0x00001000, &c);
    EXPECT_EQ(c.cut, 1);
    EXPECT_TRUE(c.mp_chip);
    EXPECT_FALSE(c.two_path);

    // A test chip with two paths, cut A.
    rtw88_identify((1u << 23) | (1u << 27), &c);
    EXPECT_EQ(c.cut, 0);
    EXPECT_FALSE(c.mp_chip);
    EXPECT_TRUE(c.two_path);
}

TEST(Rtw88Efuse, BuildsTheLogicalMapFromBothHeaders)
{
    std::vector<uint8_t> phy(RTW88_EFUSE_PHYSICAL, 0xFF);
    uint8_t              log[RTW88_EFUSE_LOGICAL];
    size_t               at = 0;

    // One byte: block 2 (0x10), words 0 and 2.
    phy[at++] = 0x2A;
    phy[at++] = 0x11;
    phy[at++] = 0x22;
    phy[at++] = 0x33;
    phy[at++] = 0x44;
    // Two bytes: block 0x20 (logical 0x100): block[2:0] = 0 in hdr1, block[6:3] = 4 in hdr2; word 3 only.
    phy[at++] = 0x0F;
    phy[at++] = 0x47;
    phy[at++] = 0x55;
    phy[at++] = 0x66;

    ASSERT_EQ(rtw88_efuse_logical(phy.data(), log), int(at));
    EXPECT_EQ(log[0x10], 0x11);
    EXPECT_EQ(log[0x11], 0x22);
    EXPECT_EQ(log[0x12], 0xFF);
    EXPECT_EQ(log[0x14], 0x33);
    EXPECT_EQ(log[0x15], 0x44);
    EXPECT_EQ(log[0x106], 0x55);
    EXPECT_EQ(log[0x107], 0x66);
    EXPECT_EQ(log[0x100], 0xFF);
}

TEST(Rtw88Efuse, RefusesABlockPastTheMap)
{
    std::vector<uint8_t> phy(RTW88_EFUSE_PHYSICAL, 0xFF);
    uint8_t              log[RTW88_EFUSE_LOGICAL];

    // Block 0x7F of two bytes: logical 0x3F8, beyond 512.
    phy[0] = 0xEF;
    phy[1] = 0xF0;
    phy[2] = phy[3] = 0;
    EXPECT_EQ(rtw88_efuse_logical(phy.data(), log), -1);
}

TEST(Rtw88Efuse, ParsesTheRtl8821cMap)
{
    std::vector<uint8_t> map(RTW88_EFUSE_LOGICAL, 0xFF);

    map[0x00] = 0x29;
    map[0x01] = 0x81;
    // Path A's 2.4 GHz CCK and BW40 bases, OFDM's difference -2; 5 GHz's bases and +1.
    for(int i = 0; i < 6; i++) map[0x10 + i] = uint8_t(0x20 + i);
    for(int i = 0; i < 5; i++) map[0x16 + i] = uint8_t(0x28 + i);
    map[0x1B] = 0xFE;
    for(int i = 0; i < 14; i++) map[0x22 + i] = uint8_t(0x30 + i);
    map[0x30]            = 0x01;
    map[0xB9]            = 0x3C;
    map[0xC1]            = 0x20;  // Bluetooth.
    map[0xC3]            = 0x01;  // Shared antenna.
    map[0xCA]            = 0x20;  // RFE 0, package 1.
    const uint8_t mac[6] = {0x00, 0xE0, 0x4C, 0x88, 0x11, 0x22};
    std::memcpy(map.data() + 0x107, mac, 6);
    map[0x100] = 0xDA;
    map[0x101] = 0x0B;
    map[0x102] = 0x11;
    map[0x103] = 0xC8;

    rtw88_efuse e;
    rtw88_efuse_parse(map.data(), &e);

    EXPECT_EQ(e.rtl_id, 0x8129);
    EXPECT_EQ(e.rfe_option, 0);
    EXPECT_EQ(e.pkg_type, 1);
    EXPECT_EQ(e.crystal_cap, 0x3C);
    EXPECT_TRUE(e.btcoex);
    EXPECT_TRUE(e.share_ant);
    EXPECT_FALSE(e.rfe_btg);
    EXPECT_EQ(e.vid, 0x0BDA);
    EXPECT_EQ(e.pid, 0xC811);
    EXPECT_EQ(std::memcmp(e.mac, mac, 6), 0);
    EXPECT_EQ(e.cck_base[5], 0x25);
    EXPECT_EQ(e.bw40_base_2g[4], 0x2C);
    EXPECT_EQ(e.ofdm_diff_2g, -2);
    EXPECT_EQ(e.bw40_base_5g[13], 0x3D);
    EXPECT_EQ(e.ofdm_diff_5g, 1);
    // What was never written takes rtw88's defaults.
    EXPECT_EQ(e.pa_type, 0);
    EXPECT_EQ(e.channel_plan, 0x7F);
    EXPECT_EQ(e.swing_2g, 0);
}

TEST(Rtw88Efuse, Rfe2And4TakeTheSecondTablesPowerAt24Ghz)
{
    std::vector<uint8_t> map(RTW88_EFUSE_LOGICAL, 0xFF);

    map[0xCA]      = 0x02;
    map[0x10]      = 0x10;  // The first table's.
    map[0x10 + 42] = 0x2A;  // The second's.

    rtw88_efuse e;
    rtw88_efuse_parse(map.data(), &e);

    EXPECT_EQ(e.rfe_option, 2);
    EXPECT_TRUE(e.rfe_btg);
    EXPECT_EQ(e.cck_base[0], 0x2A);
    EXPECT_TRUE(rtw88_rfe_supported(2));
    EXPECT_TRUE(rtw88_rfe_agc_btg(2));
    EXPECT_FALSE(rtw88_rfe_agc_btg(0));
    EXPECT_FALSE(rtw88_rfe_supported(1));
    EXPECT_FALSE(rtw88_rfe_supported(3));
}

std::vector<uint8_t> read_file(const std::string &name)
{
    std::string path = std::string(RTW88_DIR) + "/" + name;
    FILE       *f    = std::fopen(path.c_str(), "rb");

    if(!f) return {};

    std::vector<uint8_t> data(512 * 1024);
    size_t               n = std::fread(data.data(), 1, data.size(), f);

    std::fclose(f);
    data.resize(n);
    return data;
}

TEST(Rtw88Firmware, ParsesLinuxFirmwaresFile)
{
    auto data = read_file("rtw8821c_fw.bin");

    ASSERT_EQ(data.size(), 139472u);

    rtw88_firmware fw;

    ASSERT_TRUE(rtw88_firmware_parse(data.data(), data.size(), &fw));
    EXPECT_EQ(fw.signature, 0x8821);
    EXPECT_EQ(fw.version, 24);
    EXPECT_EQ(fw.subversion, 11);
    EXPECT_EQ(fw.year, 2022);
    EXPECT_EQ(fw.dmem_size, 31976u + RTW88_FW_CHECKSUM);
    EXPECT_EQ(fw.imem_size, 63240u + RTW88_FW_CHECKSUM);
    EXPECT_EQ(fw.emem_size, 44168u + RTW88_FW_CHECKSUM);
    EXPECT_EQ(fw.dmem, data.data() + RTW88_FW_HEADER);
    EXPECT_EQ(fw.imem, fw.dmem + fw.dmem_size);
    EXPECT_EQ(fw.emem, fw.imem + fw.imem_size);
    EXPECT_EQ(fw.dmem_address & 0x80000000u, 0u);

    // One byte less, and the sizes no longer add up.
    EXPECT_FALSE(rtw88_firmware_parse(data.data(), data.size() - 1, &fw));
    EXPECT_FALSE(rtw88_firmware_parse(data.data(), 10, &fw));
}

/** A register file for the power sequences. */
struct Regs
{
    std::map<uint16_t, uint8_t> r;
    std::vector<uint16_t>       written;
    uint32_t                    waited = 0;
    bool                        polls  = true;
};

uint8_t fake_read(void *c, uint16_t a) { return static_cast<Regs *>(c)->r[a]; }

void fake_write(void *c, uint16_t a, uint8_t v)
{
    static_cast<Regs *>(c)->r[a] = v;
    static_cast<Regs *>(c)->written.push_back(a);
}

void fake_delay(void *c, uint32_t us) { static_cast<Regs *>(c)->waited += us; }

bool fake_poll(void *c, uint16_t a, uint8_t mask, uint8_t value)
{
    Regs *g = static_cast<Regs *>(c);

    // The chip answers each poll, unless told not to.
    if(g->polls) g->r[a] = uint8_t((g->r[a] & ~mask) | value);

    return (g->r[a] & mask) == value;
}

TEST(Rtw88Power, RunsTheUsbCommandsOfPoweringOn)
{
    Regs         g;
    rtw88_pwr_io io = {&g, fake_read, fake_write, fake_delay, fake_poll};

    g.r[0x0005] = 0x9C;  // Bits 2, 3, 4 and 7 set: cleared by the sequence.

    EXPECT_EQ(rtw88_pwr_run(rtw88_power_on, 1, &io, nullptr), -1);
    // 0x004A bit 0 cleared (USB only), 0x0020 bit 0 set, a millisecond waited, 0x0005's bits.
    EXPECT_EQ(g.r[0x004A] & 1, 0);
    EXPECT_EQ(g.r[0x0020] & 0x09, 0x09);
    EXPECT_EQ(g.waited, 1000u);
    EXPECT_EQ(g.r[0x0005] & 0x9C, 0x00);
    // 0x10C3 bit 0 for USB; the PCI-only 0x0300 and SDIO's 0x0086 untouched.
    EXPECT_EQ(g.r[0x10C3] & 1, 1);
    EXPECT_EQ(std::count(g.written.begin(), g.written.end(), 0x0300), 0);
    EXPECT_EQ(std::count(g.written.begin(), g.written.end(), 0x0086), 0);
}

TEST(Rtw88Power, TellsThePollThatTimedOut)
{
    Regs         g;
    rtw88_pwr_io io       = {&g, fake_read, fake_write, fake_delay, fake_poll};
    unsigned     sequence = 9;

    g.polls = false;

    int i = rtw88_pwr_run(rtw88_power_on, 0, &io, &sequence);

    ASSERT_GE(i, 0);
    EXPECT_EQ(sequence, 1u);
    EXPECT_EQ(rtw88_power_on[1][i].cmd, RTW88_PWR_CMD_POLLING);
    EXPECT_EQ(rtw88_power_on[1][i].offset, 0x0006);
}

TEST(Rtw88Queues, MapsTheManagementQueueByEndpoints)
{
    rtw88_rqpn       q;
    rtw88_page_table p;

    EXPECT_FALSE(rtw88_queues(1, &q, &p));
    EXPECT_FALSE(rtw88_queues(5, &q, &p));

    // Two and three endpoints: management by the high queue's, the first.
    ASSERT_TRUE(rtw88_queues(2, &q, &p));
    EXPECT_EQ(rtw88_qsel_endpoint(&q, RTW88_QSEL_MGMT), 0);
    EXPECT_EQ(rtw88_qsel_endpoint(&q, RTW88_QSEL_BEACON), 0);
    EXPECT_EQ(rtw88_qsel_endpoint(&q, 0), 1);
    EXPECT_EQ(p.lq, 0);

    ASSERT_TRUE(rtw88_queues(3, &q, &p));
    EXPECT_EQ(rtw88_qsel_endpoint(&q, RTW88_QSEL_MGMT), 0);
    EXPECT_EQ(rtw88_qsel_endpoint(&q, 0), 2);
    EXPECT_EQ(rtw88_qsel_endpoint(&q, 6), 1);

    // Four: management by the extra queue's, the fourth.
    ASSERT_TRUE(rtw88_queues(4, &q, &p));
    EXPECT_EQ(rtw88_qsel_endpoint(&q, RTW88_QSEL_MGMT), 3);
    EXPECT_EQ(rtw88_qsel_endpoint(&q, 8), -1);
    EXPECT_EQ(p.exq, 14);
}

TEST(Rtw88Queues, LaysTheFifoOut)
{
    rtw88_fifo f;

    ASSERT_TRUE(rtw88_fifo_layout(&f));
    EXPECT_EQ(f.txff_pages, 512);
    EXPECT_EQ(f.reserved_pages, 52);
    EXPECT_EQ(f.boundary, 460);
    EXPECT_EQ(f.acq_pages, 460);
    EXPECT_EQ(f.fw_txbuf, 508);
    EXPECT_EQ(f.h2cq, 500);
    EXPECT_EQ(f.h2c_static, 492);
    EXPECT_EQ(f.h2c_info, 468);
    EXPECT_EQ(f.driver, 460);
}

}  // namespace