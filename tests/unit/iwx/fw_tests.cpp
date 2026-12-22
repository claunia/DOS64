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
 * @file fw_tests.cpp
 * @brief Tests of IWX.SYS's devices, its microcode files' TLVs, read from linux-firmware's files, and the platform NVM.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "iwx.h"

namespace
{

std::vector<uint8_t> read_file(const std::string &name)
{
    std::ifstream file(std::string(IWLWIFI_DIR) + "/" + name, std::ios::binary);

    return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

void put32(std::vector<uint8_t> &v, uint32_t value)
{
    for(int i = 0; i < 4; i++) v.push_back(uint8_t(value >> (8 * i)));
}

/** A microcode file's header, then its TLVs. */
std::vector<uint8_t> header()
{
    std::vector<uint8_t> v(sizeof(iwx_tlv_ucode_header), 0);
    uint32_t             magic = IWX_TLV_UCODE_MAGIC, version = 77u << 24 | 1u << 16;

    memcpy(v.data() + 4, &magic, 4);
    memcpy(v.data() + offsetof(iwx_tlv_ucode_header, ver), &version, 4);
    return v;
}

void tlv(std::vector<uint8_t> &v, uint32_t type, const std::vector<uint8_t> &data)
{
    put32(v, type);
    put32(v, uint32_t(data.size()));
    v.insert(v.end(), data.begin(), data.end());

    while(v.size() % 4) v.push_back(0);
}

std::vector<uint8_t> section(uint32_t offset, size_t length)
{
    std::vector<uint8_t> s;

    put32(s, offset);
    s.resize(4 + length, 0xAB);
    return s;
}

}  // namespace

TEST(IwxDevice, TheAx200AndAx210AreTaken)
{
    const iwx_device *ax200 = iwx_find_device(0x2723, 0x0084, 0x340, 0x10A100);

    ASSERT_NE(ax200, nullptr);
    EXPECT_EQ(ax200->family, IWX_FAMILY_22000);
    EXPECT_STREQ(ax200->firmware, "FIRMWARE\\iwlwifi\\iwlwifi-cc-a0-77.ucode");
    EXPECT_EQ(ax200->pnvm, nullptr);
    EXPECT_FALSE(ax200->uhb);

    // An AX210 of a subsystem iwx lists, and one of the Ty MAC's type it does not list.
    const iwx_device *ax210 = iwx_find_device(0x2725, 0x0024, 0x0420, 0x10D000);

    ASSERT_NE(ax210, nullptr);
    EXPECT_EQ(ax210->family, IWX_FAMILY_AX210);
    EXPECT_STREQ(ax210->firmware, "FIRMWARE\\iwlwifi\\iwlwifi-ty-a0-gf-a0-77.ucode");
    EXPECT_STREQ(ax210->pnvm, "FIRMWARE\\iwlwifi\\iwlwifi-ty-a0-gf-a0.pnvm");
    EXPECT_TRUE(ax210->uhb);  // 6 GHz's channels are read from its NVM, as iwx's sc_uhb_supported.
    EXPECT_EQ(iwx_find_device(0x2725, 0x1234, 0x0420, 0), ax210);

    // The So MAC's, as iwx: its own microcode.
    const iwx_device *so = iwx_find_device(0x2725, 0x0090, 0x0370, 0);

    ASSERT_NE(so, nullptr);
    EXPECT_STREQ(so->firmware, "FIRMWARE\\iwlwifi\\iwlwifi-so-a0-gf-a0-77.ucode");
    EXPECT_TRUE(so->uhb);
}

TEST(IwxDevice, OthersAreNot)
{
    EXPECT_EQ(iwx_find_device(0x2726, 0, 0, 0), nullptr);  // AX211
    EXPECT_EQ(iwx_find_device(0x02F0, 0, 0, 0), nullptr);  // AX201
    EXPECT_EQ(iwx_find_device(0x1234, 0, 0, 0), nullptr);
}

TEST(IwxFirmware, TheAx200sIsRead)
{
    std::vector<uint8_t> file = read_file("iwlwifi-cc-a0-77.ucode");
    static iwx_firmware  fw;

    ASSERT_FALSE(file.empty());
    ASSERT_EQ(iwx_parse_firmware(file.data(), file.size(), &fw), IWX_FW_OK);

    char version[32];

    iwx_fw_version_text(&fw, version, sizeof(version));
    EXPECT_STREQ(version, "77.563a6e92.0");

    // LMAC, separator, UMAC, separator, paging.
    EXPECT_EQ(fw.section_count, 50u);
    EXPECT_EQ(fw.lmac_count, 14u);
    EXPECT_EQ(fw.umac_count, 15u);
    EXPECT_EQ(fw.paging_count, 19u);
    EXPECT_EQ(fw.sections[fw.lmac_count].offset, IWX_CPU1_CPU2_SEPARATOR_SECTION);
    EXPECT_EQ(fw.sections[fw.lmac_count + fw.umac_count + 1].offset, IWX_PAGING_SEPARATOR_SECTION);
    EXPECT_EQ(fw.iml, nullptr);

    EXPECT_EQ(iwx_lookup_cmd_ver(&fw, IWX_LONG_GROUP, IWX_PHY_CONTEXT_CMD), 4);
    EXPECT_EQ(iwx_lookup_cmd_ver(&fw, IWX_DATA_PATH_GROUP, IWX_SCD_QUEUE_CONFIG_CMD), 3);
    EXPECT_EQ(iwx_lookup_notif_ver(&fw, IWX_LEGACY_GROUP, IWX_ALIVE), 6);
    EXPECT_EQ(iwx_lookup_cmd_ver(&fw, 0xEE, 0xEE), IWX_FW_CMD_VER_UNKNOWN);
    EXPECT_TRUE(iwx_fw_has_api(&fw, IWX_UCODE_TLV_API_REGULATORY_NVM_INFO));
    EXPECT_TRUE(iwx_fw_has_capa(&fw, IWX_UCODE_TLV_CAPA_LAR_SUPPORT));
}

TEST(IwxFirmware, TheAx210sHasItsImageLoader)
{
    std::vector<uint8_t> file = read_file("iwlwifi-ty-a0-gf-a0-77.ucode");
    static iwx_firmware  fw;

    ASSERT_FALSE(file.empty());
    ASSERT_EQ(iwx_parse_firmware(file.data(), file.size(), &fw), IWX_FW_OK);
    EXPECT_NE(fw.iml, nullptr);
    EXPECT_GT(fw.iml_length, 0u);
    EXPECT_EQ(fw.lmac_count, 15u);
    EXPECT_EQ(fw.umac_count, 16u);
    EXPECT_EQ(fw.paging_count, 23u);
    EXPECT_LE(fw.lmac_count + fw.umac_count, unsigned(IWX_MAX_DRAM_ENTRY));
}

TEST(IwxFirmware, TheSoMacsIsRead)
{
    // The AX210 of the So MAC's microcode, which no card here has tried: it is read as the Ty MAC's is.
    std::vector<uint8_t> file = read_file("iwlwifi-so-a0-gf-a0-77.ucode");
    static iwx_firmware  fw;

    ASSERT_FALSE(file.empty());
    ASSERT_EQ(iwx_parse_firmware(file.data(), file.size(), &fw), IWX_FW_OK);
    EXPECT_NE(fw.iml, nullptr);
    EXPECT_GT(fw.iml_length, 0u);
    EXPECT_GT(fw.lmac_count, 0u);
    EXPECT_GT(fw.umac_count, 0u);
    EXPECT_LE(fw.lmac_count + fw.umac_count, unsigned(IWX_MAX_DRAM_ENTRY));
    EXPECT_EQ(fw.lmac_count, 15u);
    EXPECT_EQ(fw.umac_count, 16u);
    EXPECT_EQ(fw.paging_count, 24u);

    // Its platform NVM comes with it. Which of its parts a card takes its SKU tells, and none here has told one: a
    // SKU that is nobody's finds none.
    std::vector<uint8_t> pnvm     = read_file("iwlwifi-so-a0-gf-a0.pnvm");
    const uint32_t       other[3] = {0x12345678, 0, 0};
    iwx_pnvm             p;

    ASSERT_FALSE(pnvm.empty());
    EXPECT_FALSE(iwx_parse_pnvm(pnvm.data(), pnvm.size(), other, 0x37 << 4, 0x10D << 12, &p));
}

TEST(IwxFirmware, ItsTlvsAreRead)
{
    std::vector<uint8_t> f = header(), flags, sku, api, capa;

    put32(flags, 0x1234);
    tlv(f, IWX_UCODE_TLV_FLAGS, flags);
    put32(sku, 0x00330018);
    tlv(f, IWX_UCODE_TLV_PHY_SKU, sku);
    put32(api, 1);
    put32(api, 1u << 3);
    tlv(f, IWX_UCODE_TLV_API_CHANGES_SET, api);
    put32(capa, 0);
    put32(capa, 1u << 5);
    tlv(f, IWX_UCODE_TLV_ENABLED_CAPABILITIES, capa);
    tlv(f, IWX_UCODE_TLV_SEC_RT, section(0x1000, 10));
    tlv(f, IWX_UCODE_TLV_SEC_RT, section(IWX_CPU1_CPU2_SEPARATOR_SECTION, 0));
    tlv(f, IWX_UCODE_TLV_SEC_RT, section(0x2000, 6));
    tlv(f, IWX_UCODE_TLV_SEC_RT, section(0x2100, 6));
    tlv(f, IWX_UCODE_TLV_SEC_INIT, section(0x3000, 4));

    static iwx_firmware fw;

    ASSERT_EQ(iwx_parse_firmware(f.data(), f.size(), &fw), IWX_FW_OK);
    EXPECT_EQ(fw.major, 77u);
    EXPECT_EQ(fw.minor, 1u);
    EXPECT_EQ(fw.capa_flags, 0x1234u);
    EXPECT_EQ(fw.phy_config, 0x00330018u);
    EXPECT_TRUE(iwx_fw_has_api(&fw, 32 + 3));
    EXPECT_FALSE(iwx_fw_has_api(&fw, 3));
    EXPECT_TRUE(iwx_fw_has_capa(&fw, 5));
    EXPECT_EQ(fw.section_count, 4u);
    EXPECT_EQ(fw.lmac_count, 1u);
    EXPECT_EQ(fw.umac_count, 2u);
    EXPECT_EQ(fw.paging_count, 0u);
    EXPECT_EQ(fw.sections[0].offset, 0x1000u);
    EXPECT_EQ(fw.sections[0].length, 10u);
    EXPECT_EQ(fw.sections[0].data[0], 0xAB);
}

TEST(IwxFirmware, BadFilesAreRefused)
{
    static iwx_firmware  fw;
    std::vector<uint8_t> f = header();

    f[4] = 0;
    EXPECT_EQ(iwx_parse_firmware(f.data(), f.size(), &fw), IWX_FW_BAD_MAGIC);

    // No regular image.
    f = header();
    EXPECT_EQ(iwx_parse_firmware(f.data(), f.size(), &fw), IWX_FW_NO_IMAGE);

    // A TLV of a type iwx does not know.
    f = header();
    tlv(f, 0x7777, {1, 2, 3, 4});
    EXPECT_EQ(iwx_parse_firmware(f.data(), f.size(), &fw), IWX_FW_BAD_TLV);
    EXPECT_EQ(fw.bad_tlv, 0x7777u);

    // One past the end.
    f = header();
    put32(f, IWX_UCODE_TLV_SEC_RT);
    put32(f, 100);
    put32(f, 0);
    EXPECT_EQ(iwx_parse_firmware(f.data(), f.size(), &fw), IWX_FW_SHORT);
}

TEST(IwxPnvm, TheSkusPartIsFound)
{
    std::vector<uint8_t> file   = read_file("iwlwifi-ty-a0-gf-a0.pnvm");
    const uint32_t       sku[3] = {0x000610D0, 0, 0};
    iwx_pnvm             p;

    ASSERT_FALSE(file.empty());

    // The Ty MAC, 0x42, and the GF radio, 0x10D.
    ASSERT_TRUE(iwx_parse_pnvm(file.data(), file.size(), sku, 0x42 << 4, 0x10D << 12, &p));
    EXPECT_GT(p.count, 0u);
    EXPECT_GT(p.total, 0u);

    // Another radio, or another SKU, has none.
    EXPECT_FALSE(iwx_parse_pnvm(file.data(), file.size(), sku, 0x42 << 4, 0x10A << 12, &p));

    const uint32_t other[3] = {0x12345678, 0, 0};

    EXPECT_FALSE(iwx_parse_pnvm(file.data(), file.size(), other, 0x42 << 4, 0x10D << 12, &p));
}

TEST(IwxErrors, NamesAreFound)
{
    EXPECT_STREQ(iwx_error_name(0x34), "NMI_INTERRUPT_WDG");
    EXPECT_STREQ(iwx_error_name(0x20000038), "BAD_COMMAND");
    EXPECT_STREQ(iwx_error_name(0x1234), "ADVANCED_SYSASSERT");
}