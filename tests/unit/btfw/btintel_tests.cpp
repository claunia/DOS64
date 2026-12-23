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
 * @file btintel_tests.cpp
 * @brief Tests of BTINTEL.SYS's firmware files (D377): Intel Read Version's TLVs, the files' names, and the Secure Send
 * fragments and DDC records of linux-firmware's ibt-0041-0041 files, the AX210's.
 */

#include <gtest/gtest.h>

#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "btintel/fw.h"

namespace
{

std::vector<uint8_t> read_file(const std::string &name)
{
    std::ifstream file(std::string(IBT_DIR) + "/" + name, std::ios::binary);

    return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

void tlv(std::vector<uint8_t> &v, uint8_t type, std::vector<uint8_t> data)
{
    v.push_back(type);
    v.push_back(uint8_t(data.size()));
    v.insert(v.end(), data.begin(), data.end());
}

std::vector<uint8_t> le32(uint32_t value)
{ return {uint8_t(value), uint8_t(value >> 8), uint8_t(value >> 16), uint8_t(value >> 24)}; }

/** An AX210 in its bootloader, as Intel Read Version with FFh answers: its tops, its variant 17h, ECDSA. */
std::vector<uint8_t> ax210_boot()
{
    std::vector<uint8_t> v = {0x00};

    tlv(v, 0x10, le32(0x00000410));
    tlv(v, 0x11, le32(0x00000410));
    tlv(v, 0x12, le32(0x00173700));
    tlv(v, 0x16, {0x00, 0x00});
    tlv(v, 0x1C, {0x01});
    tlv(v, 0x1D, {0x26, 0x24});
    tlv(v, 0x1E, {0x03});
    tlv(v, 0x1F, le32(0x00012345));
    tlv(v, 0x28, {0x01});
    tlv(v, 0x2E, {0x00});
    tlv(v, 0x2F, {0x01});
    tlv(v, 0x30, {1, 2, 3, 4, 5, 6});
    tlv(v, 0x50, std::vector<uint8_t>(40, 0x55));  // One BTINTEL.SYS has no use for.
    return v;
}

struct Fragment
{
    uint8_t              type;
    std::vector<uint8_t> data;
};

int collect(void *context, uint8_t type, const uint8_t *data, uint8_t length)
{
    static_cast<std::vector<Fragment> *>(context)->push_back({type, std::vector<uint8_t>(data, data + length)});
    return 0;
}

int refuse(void *context, uint8_t, const uint8_t *, uint8_t)
{
    int *count = static_cast<int *>(context);

    return ++*count == 3 ? -21 : 0;
}

int records(void *context, const uint8_t *data, uint8_t length)
{
    static_cast<std::vector<std::vector<uint8_t>> *>(context)->emplace_back(data, data + length);
    return 0;
}

}  // namespace

TEST(BtintelVersion, TheTlvsAreRead)
{
    std::vector<uint8_t> reply = ax210_boot();
    btintel_version      v;

    ASSERT_TRUE(btintel_parse_version(reply.data(), reply.size(), &v));
    EXPECT_EQ(v.cnvi_top, 0x410u);
    EXPECT_EQ(v.cnvr_top, 0x410u);
    EXPECT_EQ(btintel_hw_variant(&v), 0x17);
    EXPECT_EQ(v.image, BTINTEL_IMAGE_BOOT);
    EXPECT_EQ(v.timestamp, 0x2426);
    EXPECT_EQ(v.build_type, 3);
    EXPECT_EQ(v.build_num, 0x12345u);
    EXPECT_EQ(v.secure_boot, 1);
    EXPECT_EQ(v.limited_cce, 0);
    EXPECT_EQ(v.sbe_type, 1);
    EXPECT_EQ(v.otp_address[5], 6);
    EXPECT_FALSE(btintel_legacy_version(reply.data(), reply.size()));
}

TEST(BtintelVersion, AFailureACutTlvAndTheOlderVersionAreRefused)
{
    std::vector<uint8_t> reply = ax210_boot();
    btintel_version      v;

    reply[0] = 0x01;
    EXPECT_FALSE(btintel_parse_version(reply.data(), reply.size(), &v));

    reply = ax210_boot();
    EXPECT_FALSE(btintel_parse_version(reply.data(), reply.size() - 1, &v));

    std::vector<uint8_t> legacy = {0x00, 0x37, 0x11, 0x10, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00};

    EXPECT_TRUE(btintel_legacy_version(legacy.data(), legacy.size()));
    EXPECT_FALSE(btintel_parse_version(legacy.data(), legacy.size(), &v));
}

TEST(BtintelFiles, TheTopsNameThem)
{
    btintel_version v = {};
    char            name[32];

    v.cnvi_top = 0x00000410;
    v.cnvr_top = 0x00000410;
    btintel_file_name(&v, "sfi", name, sizeof(name));
    EXPECT_STREQ(name, "ibt-0041-0041.sfi");

    // The step goes in the nibble before the type's, and the type's last nibble first.
    v.cnvi_top = 0x01000410;
    v.cnvr_top = 0x00000412;
    btintel_file_name(&v, "ddc", name, sizeof(name));
    EXPECT_STREQ(name, "ibt-0141-2041.ddc");

    btintel_file_name(&v, "ddc", name, 8);
    EXPECT_STREQ(name, "ibt-014");
}

TEST(BtintelSfi, TheAx210sFileGoesWithItsEcdsaHeader)
{
    std::vector<uint8_t> sfi = read_file("ibt-0041-0041.sfi");

    ASSERT_GT(sfi.size(), 964u);

    std::vector<Fragment> sent;
    uint32_t              boot_param = 0;

    ASSERT_EQ(btintel_send_sfi(sfi.data(), sfi.size(), 0x17, 1, collect, &sent, &boot_param), 0);
    ASSERT_GT(sent.size(), 3u);

    // The ECDSA header: its CSS header, public key and signature, after the RSA header.
    EXPECT_EQ(sent[0].type, 0x00);
    EXPECT_EQ(sent[0].data, std::vector<uint8_t>(sfi.begin() + 644, sfi.begin() + 772));
    EXPECT_EQ(sent[1].type, 0x03);
    EXPECT_EQ(sent[1].data.size(), 96u);
    EXPECT_EQ(sent[2].type, 0x02);
    EXPECT_EQ(sent[2].data, std::vector<uint8_t>(sfi.begin() + 868, sfi.begin() + 964));

    // Then the commands, whole, in fragments of 252 bytes or ending aligned on a command's end.
    std::vector<uint8_t> commands;

    for(size_t i = 3; i < sent.size(); i++)
    {
        EXPECT_EQ(sent[i].type, 0x01);
        EXPECT_LE(sent[i].data.size(), 252u);
        EXPECT_TRUE(sent[i].data.size() == 252 || sent[i].data.size() % 4 == 0) << i;
        commands.insert(commands.end(), sent[i].data.begin(), sent[i].data.end());
    }

    EXPECT_EQ(commands, std::vector<uint8_t>(sfi.begin() + 964, sfi.end()));
    EXPECT_NE(boot_param, 0u);
}

TEST(BtintelSfi, TheRsaHeaderGoesInHalvesWithoutTheExponent)
{
    std::vector<uint8_t>  sfi = read_file("ibt-0041-0041.sfi");
    std::vector<Fragment> sent;
    uint32_t              boot_param = 0;

    ASSERT_EQ(btintel_send_sfi(sfi.data(), sfi.size(), 0x17, 0, collect, &sent, &boot_param), 0);
    ASSERT_GT(sent.size(), 5u);

    const uint8_t types[5] = {0x00, 0x03, 0x03, 0x02, 0x02};
    const size_t  at[5]    = {0, 128, 256, 388, 516};

    for(int i = 0; i < 5; i++)
    {
        EXPECT_EQ(sent[i].type, types[i]);
        EXPECT_EQ(sent[i].data, std::vector<uint8_t>(sfi.begin() + at[i], sfi.begin() + at[i] + 128));
    }

    // The commands are the same, after both headers.
    EXPECT_EQ(sent[5].data, std::vector<uint8_t>(sfi.begin() + 964, sfi.begin() + 964 + sent[5].data.size()));
}

TEST(BtintelSfi, FilesNotOfTheLayoutAndSendingErrorsStop)
{
    std::vector<uint8_t>  sfi = read_file("ibt-0041-0041.sfi");
    std::vector<Fragment> sent;
    uint32_t              boot_param;

    EXPECT_EQ(btintel_send_sfi(sfi.data(), sfi.size(), 0x17, 2, collect, &sent, &boot_param), BTINTEL_E_FORMAT);
    EXPECT_EQ(btintel_send_sfi(sfi.data(), 900, 0x17, 1, collect, &sent, &boot_param), BTINTEL_E_FORMAT);
    EXPECT_EQ(btintel_send_sfi(sfi.data(), sfi.size(), 0x15, 1, collect, &sent, &boot_param), BTINTEL_E_FORMAT);
    EXPECT_TRUE(sent.empty());

    // A command cut short at the end.
    sent.clear();
    EXPECT_EQ(btintel_send_sfi(sfi.data(), sfi.size() - 1, 0x17, 1, collect, &sent, &boot_param), BTINTEL_E_FORMAT);

    int count = 0;

    EXPECT_EQ(btintel_send_sfi(sfi.data(), sfi.size(), 0x17, 1, refuse, &count, &boot_param), -21);
    EXPECT_EQ(count, 3);
}

TEST(BtintelDdc, TheAx210sSettingsAreTwoRecords)
{
    std::vector<uint8_t>              ddc = read_file("ibt-0041-0041.ddc");
    std::vector<std::vector<uint8_t>> sent;

    ASSERT_EQ(btintel_send_ddc(ddc.data(), ddc.size(), records, &sent), 0);
    ASSERT_EQ(sent.size(), 2u);
    EXPECT_EQ(sent[0], std::vector<uint8_t>({0x03, 0x28, 0x01, 0x18}));
    EXPECT_EQ(sent[1], std::vector<uint8_t>({0x04, 0x29, 0x01, 0x03, 0x00}));

    sent.clear();
    EXPECT_EQ(btintel_send_ddc(ddc.data(), ddc.size() - 1, records, &sent), BTINTEL_E_FORMAT);
    EXPECT_EQ(sent.size(), 1u);
}