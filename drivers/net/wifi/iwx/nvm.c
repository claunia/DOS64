// SPDX-License-Identifier: ISC AND BSD-3-Clause
/*
 * This file is part of DOS64.
 * Copyright (c) 2014, 2016 genua gmbh <info@genua.de>
 *   Author: Stefan Sperling <stsp@openbsd.org>
 * Copyright (c) 2014 Fixup Software Ltd.
 * Copyright (c) 2017, 2019, 2020 Stefan Sperling <stsp@openbsd.org>
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 *
 * Based on BSD-licensed source modules in the Linux iwlwifi driver, which were used as the reference documentation
 * for OpenBSD's implementation, under this licence:
 *
 * Copyright(c) 2017 Intel Deutschland GmbH
 * Copyright(c) 2018 - 2019 Intel Corporation
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 *  * Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 *  * Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in
 *    the documentation and/or other materials provided with the
 *    distribution.
 *  * Neither the name Intel Corporation nor the names of its
 *    contributors may be used to endorse or promote products derived
 *    from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
/**
 * @file nvm.c
 * @brief IWX.SYS: the device's NVM, as the firmware tells it, its channels and its address.
 *
 * Ported from OpenBSD's if_iwx.c 1.230: iwx_nvm_get(), iwx_init_channel_map(), the channel part of
 * iwx_send_update_mcc_cmd(), iwx_flip_hw_address() and iwx_is_valid_mac_addr(). The channels are those of 2.4 GHz and
 * 5 GHz, as net80211 takes, without 6 GHz, whose numbers the 802.11 layer cannot tell from 2.4 GHz's. The device's
 * 802.11n is iwx_setup_ht_rates()'s, with iwx_attach()'s HT capabilities and A-MPDU parameters, on 20 MHz alone.
 */

#include <string.h>

#include "iwx.h"

/// iwx_nvm_channels_8000[] and iwx_nvm_channels_uhb[], which differ only after the 51 channels taken.
static const uint8_t nvm_channels[IWX_CHANNELS_MAX] = {// 2.4 GHz
                                                       1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14,
                                                       // 5 GHz
                                                       36, 40, 44, 48, 52, 56, 60, 64, 68, 72, 76, 80, 84, 88, 92, 96,
                                                       100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 144, 149,
                                                       153, 157, 161, 165, 169, 173, 177, 181};

#define IWX_NUM_2GHZ_CHANNELS 14

static uint32_t read32(const uint8_t *p)
{
    uint32_t v;

    memcpy(&v, p, sizeof(v));
    return v;
}

unsigned iwx_channel_mhz(unsigned number)
{
    if(number == 14) return 2484;
    if(number >= 1 && number < 14) return 2407 + 5 * number;
    if(number >= 32 && number <= 196) return 5000 + 5 * number;

    return 0;
}

bool iwx_parse_nvm(const void *response, size_t length, bool v4, bool lar_supported, iwx_nvm *nvm)
{
    const uint8_t *r = response;

    memset(nvm, 0, sizeof(*nvm));

    if(length != (v4 ? sizeof(struct iwx_nvm_get_info_rsp) : sizeof(struct iwx_nvm_get_info_rsp_v3))) return false;

    // The response's parts but the regulatory one are the same in versions 3 and 4.
    const struct iwx_nvm_get_info_rsp *rsp = response;
    uint32_t                           mac_flags;

    memcpy(&mac_flags, r + offsetof(struct iwx_nvm_get_info_rsp, mac_sku.mac_sku_flags), sizeof(mac_flags));
    memcpy(&nvm->version, r + offsetof(struct iwx_nvm_get_info_rsp, general.nvm_version), sizeof(nvm->version));
    nvm->addresses     = rsp->general.n_hw_addrs;
    nvm->mac_sku_flags = mac_flags;
    nvm->vht           = mac_flags & IWX_NVM_MAC_SKU_FLAGS_802_11AC_ENABLED;
    nvm->ht            = mac_flags & IWX_NVM_MAC_SKU_FLAGS_802_11N_ENABLED;
    nvm->he            = mac_flags & IWX_NVM_MAC_SKU_FLAGS_802_11AX_ENABLED;
    nvm->band_24       = mac_flags & IWX_NVM_MAC_SKU_FLAGS_BAND_2_4_ENABLED;
    nvm->band_5        = mac_flags & IWX_NVM_MAC_SKU_FLAGS_BAND_5_2_ENABLED;
    nvm->mimo_disabled = mac_flags & IWX_NVM_MAC_SKU_FLAGS_MIMO_DISABLED;
    nvm->valid_tx_ant  = (uint8_t)read32(r + offsetof(struct iwx_nvm_get_info_rsp, phy_sku.tx_chains));
    nvm->valid_rx_ant  = (uint8_t)read32(r + offsetof(struct iwx_nvm_get_info_rsp, phy_sku.rx_chains));
    nvm->lar = read32(r + offsetof(struct iwx_nvm_get_info_rsp, regulatory.lar_enabled)) != 0 && lar_supported;
    return true;
}

unsigned iwx_channel_map(const void *profile, unsigned count, bool v4, bool uhb, bool band_5, iwx_channel *channels)
{
    const uint8_t *p = profile;
    unsigned       n = 0;

    (void)uhb;

    // net80211 cannot take 6 GHz's channel numbers, nor can the 802.11 layer: those past 5 GHz are left out.
    for(unsigned i = 0; i < count && i < IWX_CHANNELS_MAX; i++)
    {
        uint32_t flags;

        if(v4)
            flags = read32(p + 4 * i);
        else
            flags = (uint32_t)p[2 * i] | (uint32_t)p[2 * i + 1] << 8;

        bool is_5ghz = i >= IWX_NUM_2GHZ_CHANNELS;

        if(is_5ghz && !band_5) flags &= ~IWX_NVM_CHANNEL_VALID;

        if(!(flags & IWX_NVM_CHANNEL_VALID)) continue;

        channels[n].number = nvm_channels[i];
        channels[n].mhz    = (uint16_t)iwx_channel_mhz(nvm_channels[i]);

        // No active scan where it is not allowed, nor where radar must be watched for.
        channels[n].flags =
            !(flags & IWX_NVM_CHANNEL_ACTIVE) || (flags & IWX_NVM_CHANNEL_RADAR) ? IWX_CHANNEL_PASSIVE : 0;
        n++;
    }

    return n;
}

unsigned iwx_nvm_channels(const void *response, bool v4, bool uhb, bool band_5, iwx_channel *channels)
{
    const uint8_t *r = response;

    if(v4)
        return iwx_channel_map(r + offsetof(struct iwx_nvm_get_info_rsp, regulatory.channel_profile), IWX_NUM_CHANNELS,
                               true, uhb, band_5, channels);

    return iwx_channel_map(r + offsetof(struct iwx_nvm_get_info_rsp_v3, regulatory.channel_profile),
                           IWX_NUM_CHANNELS_V1, false, uhb, band_5, channels);
}

int iwx_mcc_channels(const void *response, size_t length, bool uhb, bool band_5, iwx_channel *channels, uint16_t *mcc)
{
    const uint8_t *r = response;

    // The response of version 3 and 4 are alike, as iwx has them, with 32 bits a channel.
    if(length < sizeof(struct iwx_mcc_update_resp_v4)) return -1;

    uint32_t n = read32(r + offsetof(struct iwx_mcc_update_resp_v4, n_channels));

    if(length != sizeof(struct iwx_mcc_update_resp_v4) + 4 * (size_t)n) return -1;

    memcpy(mcc, r + offsetof(struct iwx_mcc_update_resp_v4, mcc), sizeof(*mcc));
    return (int)iwx_channel_map(r + sizeof(struct iwx_mcc_update_resp_v4), n, true, uhb, band_5, channels);
}

void iwx_flip_hw_address(uint32_t mac_addr0, uint32_t mac_addr1, uint8_t address[6])
{
    address[0] = (uint8_t)(mac_addr0 >> 24);
    address[1] = (uint8_t)(mac_addr0 >> 16);
    address[2] = (uint8_t)(mac_addr0 >> 8);
    address[3] = (uint8_t)mac_addr0;
    address[4] = (uint8_t)(mac_addr1 >> 8);
    address[5] = (uint8_t)mac_addr1;
}

bool iwx_valid_mac_address(const uint8_t address[6])
{
    static const uint8_t reserved[6] = {0x02, 0xCC, 0xAA, 0xFF, 0xEE, 0x00};
    static const uint8_t zero[6]     = {0};
    static const uint8_t all[6]      = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

    return memcmp(address, reserved, 6) != 0 && memcmp(address, zero, 6) != 0 && memcmp(address, all, 6) != 0 &&
           !(address[0] & 1);
}

/** iwx_fw_num_ant(): the antennas of a mask. */
static unsigned antennas(uint8_t mask) { return (mask & 1u) + (mask >> 1 & 1u) + (mask >> 2 & 1u); }

bool iwx_ht_capabilities(const iwx_nvm *nvm, uint8_t valid_tx_ant, uint8_t valid_rx_ant, iwx_ht_caps *caps)
{
    memset(caps, 0, sizeof(*caps));

    if(!nvm->ht) return false;

    // Short GI at 20 MHz and SM power save disabled, as iwx_attach(), without its 40 MHz ones; RX STBC of one stream,
    // and TX STBC with two antennas, as iwx_setup_ht_rates().
    caps->ht           = true;
    caps->tx_stbc      = antennas(valid_tx_ant) > 1;
    caps->capabilities = 0x0020 | 0x000C | 0x0100 | (caps->tx_stbc ? 0x0080 : 0);
    caps->ampdu        = 0x14 | 0x03;
    caps->mcs[0]       = 0xFF;
    caps->mcs[12]      = 0x01;  // TX MCS Set Defined: what it sends is what it receives.

    // iwx_mimo_enabled(): MCS 8 to 15 when two of the antennas receive.
    caps->mimo =
        !nvm->mimo_disabled && ((valid_rx_ant & IWX_ANT_AB) == IWX_ANT_AB || (valid_rx_ant & IWX_ANT_BC) == IWX_ANT_BC);

    if(caps->mimo) caps->mcs[1] = 0xFF;

    return true;
}