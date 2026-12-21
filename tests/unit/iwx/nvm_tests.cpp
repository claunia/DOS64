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
 * @file nvm_tests.cpp
 * @brief Tests of IWX.SYS's NVM: the NVM_GET_INFO answer, the channels it allows, the MCC_UPDATE answer and the
 * address.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "iwx.h"

namespace
{

/** An NVM_GET_INFO answer of version 4: both bands, 802.11n and ac, LAR, channels valid and active unless told. */
iwx_nvm_get_info_rsp answer()
{
    iwx_nvm_get_info_rsp r;

    memset(&r, 0, sizeof(r));
    r.general.nvm_version    = 0x0A1D;
    r.general.n_hw_addrs     = 1;
    r.mac_sku.mac_sku_flags  = IWX_NVM_MAC_SKU_FLAGS_BAND_2_4_ENABLED | IWX_NVM_MAC_SKU_FLAGS_BAND_5_2_ENABLED |
                               IWX_NVM_MAC_SKU_FLAGS_802_11N_ENABLED | IWX_NVM_MAC_SKU_FLAGS_802_11AC_ENABLED;
    r.phy_sku.tx_chains      = 3;
    r.phy_sku.rx_chains      = 3;
    r.regulatory.lar_enabled = 1;
    r.regulatory.n_channels  = IWX_NUM_CHANNELS;

    for(int i = 0; i < IWX_NUM_CHANNELS; i++)
        r.regulatory.channel_profile[i] = IWX_NVM_CHANNEL_VALID | IWX_NVM_CHANNEL_ACTIVE;

    return r;
}

}  // namespace

TEST(IwxNvm, TheAnswerIsRead)
{
    iwx_nvm_get_info_rsp r = answer();
    iwx_nvm              nvm;

    ASSERT_TRUE(iwx_parse_nvm(&r, sizeof(r), true, true, &nvm));
    EXPECT_EQ(nvm.version, 0x0A1D);
    EXPECT_TRUE(nvm.band_24);
    EXPECT_TRUE(nvm.band_5);
    EXPECT_TRUE(nvm.ht);
    EXPECT_TRUE(nvm.vht);
    EXPECT_FALSE(nvm.he);
    EXPECT_EQ(nvm.valid_tx_ant, 3);
    EXPECT_TRUE(nvm.lar);

    // LAR only when the firmware supports it; a version 3 answer is shorter.
    ASSERT_TRUE(iwx_parse_nvm(&r, sizeof(r), true, false, &nvm));
    EXPECT_FALSE(nvm.lar);
    EXPECT_FALSE(iwx_parse_nvm(&r, sizeof(r), false, true, &nvm));
    EXPECT_TRUE(iwx_parse_nvm(&r, sizeof(iwx_nvm_get_info_rsp_v3), false, true, &nvm));
}

TEST(IwxNvm, ChannelsOfEveryBand)
{
    iwx_nvm_get_info_rsp r = answer();
    iwx_channel          c[IWX_CHANNELS_MAX];

    // 12 and 13 passive, 14 not valid; 52 has radar; 6 GHz's channel 1 allows 160 MHz, 5 GHz's 36 40 MHz.
    r.regulatory.channel_profile[11] = IWX_NVM_CHANNEL_VALID;
    r.regulatory.channel_profile[12] = IWX_NVM_CHANNEL_VALID;
    r.regulatory.channel_profile[13] = 0;
    r.regulatory.channel_profile[18] |= IWX_NVM_CHANNEL_RADAR;
    r.regulatory.channel_profile[14] |= IWX_NVM_CHANNEL_40MHZ;
    r.regulatory.channel_profile[51] |= IWX_NVM_CHANNEL_40MHZ | IWX_NVM_CHANNEL_80MHZ | IWX_NVM_CHANNEL_160MHZ;

    unsigned n = iwx_nvm_channels(&r, true, true, true, c);

    ASSERT_EQ(n, 109u);
    EXPECT_EQ(c[0].number, 1);
    EXPECT_EQ(c[0].mhz, 2412);
    EXPECT_EQ(c[0].flags & IWX_CHANNEL_PASSIVE, 0);
    EXPECT_EQ(c[11].number, 12);
    EXPECT_EQ(c[11].flags & IWX_CHANNEL_PASSIVE, IWX_CHANNEL_PASSIVE);
    EXPECT_EQ(c[13].number, 36);
    EXPECT_EQ(c[13].mhz, 5180);
    EXPECT_EQ(c[13].flags, IWX_CHANNEL_NO_80MHZ | IWX_CHANNEL_NO_160MHZ);
    EXPECT_EQ(c[17].number, 52);
    EXPECT_EQ(c[17].flags & IWX_CHANNEL_PASSIVE, IWX_CHANNEL_PASSIVE);
    EXPECT_EQ(c[49].number, 181);
    EXPECT_EQ(c[49].mhz, 5905);

    // 6 GHz's, by their frequency: channel 1 at 5955 MHz, of every width, to 233 at 7115 MHz.
    EXPECT_EQ(c[50].number, 1);
    EXPECT_EQ(c[50].mhz, 5955);
    EXPECT_EQ(c[50].flags, 0);
    EXPECT_EQ(c[51].number, 5);
    EXPECT_EQ(c[51].mhz, 5975);
    EXPECT_EQ(c[51].flags, IWX_CHANNEL_NO_40MHZ | IWX_CHANNEL_NO_80MHZ | IWX_CHANNEL_NO_160MHZ);
    EXPECT_EQ(c[n - 1].number, 233);
    EXPECT_EQ(c[n - 1].mhz, 7115);

    // Without the ultra high band, 2.4 and 5 GHz alone; without 5 GHz, 2.4 and 6 GHz.
    EXPECT_EQ(iwx_nvm_channels(&r, true, false, true, c), 50u);
    EXPECT_EQ(iwx_nvm_channels(&r, true, true, false, c), 13u + 59u);
}

TEST(IwxNvm, BandsByFrequency)
{
    EXPECT_EQ(iwx_mhz_band(2484), IWX_PHY_BAND_24);
    EXPECT_EQ(iwx_mhz_band(5885), IWX_PHY_BAND_5);
    EXPECT_EQ(iwx_mhz_band(5935), IWX_PHY_BAND_6);
    EXPECT_EQ(iwx_mhz_band(7115), IWX_PHY_BAND_6);
    EXPECT_EQ(iwx_mhz_number(5935), 2u);
    EXPECT_EQ(iwx_mhz_number(6135), 37u);
    EXPECT_EQ(iwx_mhz_number(5180), 36u);
    EXPECT_EQ(iwx_mhz_number(2437), 6u);
    EXPECT_EQ(iwx_mhz(IWX_PHY_BAND_6, 1), 5955u);
    EXPECT_EQ(iwx_mhz(IWX_PHY_BAND_6, 2), 5935u);
    EXPECT_EQ(iwx_mhz(IWX_PHY_BAND_5, 36), 5180u);
    EXPECT_EQ(iwx_mhz(IWX_PHY_BAND_24, 14), 2484u);
    EXPECT_EQ(iwx_mhz(IWX_PHY_BAND_24, 15), 0u);
}

TEST(IwxNvm, Version3ChannelsAre16Bits)
{
    iwx_nvm_get_info_rsp_v3 r;
    iwx_channel             c[IWX_CHANNELS_MAX];

    memset(&r, 0, sizeof(r));
    r.regulatory.channel_profile[0]  = IWX_NVM_CHANNEL_VALID | IWX_NVM_CHANNEL_ACTIVE;
    r.regulatory.channel_profile[14] = IWX_NVM_CHANNEL_VALID;
    ASSERT_EQ(iwx_nvm_channels(&r, false, false, true, c), 2u);
    EXPECT_EQ(c[0].number, 1);
    EXPECT_EQ(c[1].number, 36);
    EXPECT_EQ(c[1].flags & IWX_CHANNEL_PASSIVE, IWX_CHANNEL_PASSIVE);
}

TEST(IwxNvm, MccAnswerGivesTheChannels)
{
    std::vector<uint8_t>   buffer(sizeof(iwx_mcc_update_resp_v4) + 4 * 3, 0);
    iwx_mcc_update_resp_v4 r;
    uint32_t               profile[3] = {IWX_NVM_CHANNEL_VALID | IWX_NVM_CHANNEL_ACTIVE, 0, IWX_NVM_CHANNEL_VALID};
    iwx_channel            c[IWX_CHANNELS_MAX];
    uint16_t               mcc = 0;

    memset(&r, 0, sizeof(r));
    r.mcc        = 'Z' << 8 | 'Z';
    r.n_channels = 3;
    memcpy(buffer.data(), &r, sizeof(r));
    memcpy(buffer.data() + sizeof(r), profile, sizeof(profile));
    ASSERT_EQ(iwx_mcc_channels(buffer.data(), buffer.size(), false, true, c, &mcc), 2);
    EXPECT_EQ(mcc, 'Z' << 8 | 'Z');
    EXPECT_EQ(c[1].number, 3);
    EXPECT_EQ(c[1].flags & IWX_CHANNEL_PASSIVE, IWX_CHANNEL_PASSIVE);
    EXPECT_EQ(iwx_mcc_channels(buffer.data(), buffer.size() - 1, false, true, c, &mcc), -1);
}

TEST(IwxNvm, TheAddressIsFlipped)
{
    uint8_t a[6];

    iwx_flip_hw_address(0x001B2133, 0x00004455, a);
    EXPECT_EQ(a[0], 0x00);
    EXPECT_EQ(a[1], 0x1B);
    EXPECT_EQ(a[2], 0x21);
    EXPECT_EQ(a[3], 0x33);
    EXPECT_EQ(a[4], 0x44);
    EXPECT_EQ(a[5], 0x55);
    EXPECT_TRUE(iwx_valid_mac_address(a));

    const uint8_t reserved[6]  = {0x02, 0xCC, 0xAA, 0xFF, 0xEE, 0x00};
    const uint8_t multicast[6] = {0x01, 0, 0, 0, 0, 1};
    const uint8_t zero[6]      = {0};

    EXPECT_FALSE(iwx_valid_mac_address(reserved));
    EXPECT_FALSE(iwx_valid_mac_address(multicast));
    EXPECT_FALSE(iwx_valid_mac_address(zero));
}

TEST(IwxNvm, ChannelFrequencies)
{
    EXPECT_EQ(iwx_channel_mhz(1), 2412u);
    EXPECT_EQ(iwx_channel_mhz(13), 2472u);
    EXPECT_EQ(iwx_channel_mhz(14), 2484u);
    EXPECT_EQ(iwx_channel_mhz(36), 5180u);
    EXPECT_EQ(iwx_channel_mhz(165), 5825u);
    EXPECT_EQ(iwx_channel_mhz(0), 0u);
    EXPECT_EQ(iwx_channel_mhz(20), 0u);
}