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
 * 5 GHz, as net80211 takes, and 6 GHz's, iwx_nvm_channels_uhb[]'s last 59, which OpenBSD leaves out as net80211
 * cannot tell their numbers from 2.4 GHz's and the 802.11 layer can by their frequency (D305); each with the widths
 * its NVM flags allow, as iwx_init_channel_map() gives net80211's channels 40, 80 and 160 MHz. The device's 802.11n is
 * iwx_setup_ht_rates()'s, with iwx_attach()'s HT capabilities, 40 MHz and its short guard interval included, and
 * A-MPDU parameters. Its 802.11ax, which OpenBSD does not have, is written from IEEE 802.11ax-2021's HE Capabilities
 * element (9.4.2.248) and HE 6 GHz Band Capabilities element (9.4.2.263), of what the NVM's SKU, the antennas and the
 * channels tell (D306).
 */

#include <string.h>

#include "iwx.h"

/// iwx_nvm_channels_uhb[], whose first 51 are iwx_nvm_channels_8000[].
static const uint8_t nvm_channels[IWX_CHANNELS_MAX] = {
    // 2.4 GHz
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14,
    // 5 GHz
    36, 40, 44, 48, 52, 56, 60, 64, 68, 72, 76, 80, 84, 88, 92, 96, 100, 104, 108, 112, 116, 120, 124, 128, 132, 136,
    140, 144, 149, 153, 157, 161, 165, 169, 173, 177, 181,
    // 6 GHz
    1, 5, 9, 13, 17, 21, 25, 29, 33, 37, 41, 45, 49, 53, 57, 61, 65, 69, 73, 77, 81, 85, 89, 93, 97, 101, 105, 109, 113,
    117, 121, 125, 129, 133, 137, 141, 145, 149, 153, 157, 161, 165, 169, 173, 177, 181, 185, 189, 193, 197, 201, 205,
    209, 213, 217, 221, 225, 229, 233};

#define IWX_NUM_2GHZ_CHANNELS 14
#define IWX_NUM_5GHZ_CHANNELS 37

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

uint8_t iwx_mhz_band(unsigned mhz)
{
    if(mhz < IWX_MHZ_5GHZ) return IWX_PHY_BAND_24;

    return mhz < IWX_MHZ_6GHZ ? IWX_PHY_BAND_5 : IWX_PHY_BAND_6;
}

unsigned iwx_mhz_number(unsigned mhz)
{
    switch(iwx_mhz_band(mhz))
    {
        case IWX_PHY_BAND_24:
            return mhz == 2484 ? 14 : mhz >= 2412 ? (mhz - 2407) / 5 : 0;
        case IWX_PHY_BAND_5:
            return mhz >= 5000 ? (mhz - 5000) / 5 : (mhz - 4000) / 5;
        default:
            return mhz == 5935 ? 2 : mhz >= 5955 ? (mhz - 5950) / 5 : 0;
    }
}

unsigned iwx_mhz(uint8_t band, unsigned number)
{
    switch(band)
    {
        case IWX_PHY_BAND_24:
            return number >= 1 && number <= 14 ? iwx_channel_mhz(number) : 0;
        case IWX_PHY_BAND_5:
            return number >= 32 && number <= 196 ? 5000 + 5 * number : 0;
        case IWX_PHY_BAND_6:
            return number == 2 ? 5935 : number >= 1 && number <= 233 ? 5950 + 5 * number : 0;
        default:
            return 0;
    }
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
    const uint8_t *p     = profile;
    unsigned       n     = 0;
    unsigned       limit = uhb ? IWX_CHANNELS_MAX : IWX_NUM_2GHZ_CHANNELS + IWX_NUM_5GHZ_CHANNELS;

    // 6 GHz's channels follow 5 GHz's, on a device of the ultra high band; the 802.11 layer tells them apart by their
    // frequency.
    for(unsigned i = 0; i < count && i < limit; i++)
    {
        uint32_t flags;

        if(v4)
            flags = read32(p + 4 * i);
        else
            flags = (uint32_t)p[2 * i] | (uint32_t)p[2 * i + 1] << 8;

        bool    is_5ghz = i >= IWX_NUM_2GHZ_CHANNELS && i < IWX_NUM_2GHZ_CHANNELS + IWX_NUM_5GHZ_CHANNELS;
        bool    is_6ghz = i >= IWX_NUM_2GHZ_CHANNELS + IWX_NUM_5GHZ_CHANNELS;
        uint8_t band    = is_6ghz ? IWX_PHY_BAND_6 : is_5ghz ? IWX_PHY_BAND_5 : IWX_PHY_BAND_24;

        if(is_5ghz && !band_5) flags &= ~IWX_NVM_CHANNEL_VALID;

        if(!(flags & IWX_NVM_CHANNEL_VALID)) continue;

        channels[n].number = nvm_channels[i];
        channels[n].mhz    = (uint16_t)iwx_mhz(band, nvm_channels[i]);

        // No active scan where it is not allowed, nor where radar must be watched for; the widths its flags allow.
        channels[n].flags =
            (uint8_t)((!(flags & IWX_NVM_CHANNEL_ACTIVE) || (flags & IWX_NVM_CHANNEL_RADAR) ? IWX_CHANNEL_PASSIVE : 0) |
                      (flags & IWX_NVM_CHANNEL_40MHZ ? 0 : IWX_CHANNEL_NO_40MHZ) |
                      (flags & IWX_NVM_CHANNEL_80MHZ ? 0 : IWX_CHANNEL_NO_80MHZ) |
                      (flags & IWX_NVM_CHANNEL_160MHZ ? 0 : IWX_CHANNEL_NO_160MHZ));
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

    // Short GI at 20 and 40 MHz, 20/40 MHz channels and SM power save disabled, as iwx_attach(); RX STBC of one
    // stream, and TX STBC with two antennas, as iwx_setup_ht_rates().
    caps->ht           = true;
    caps->tx_stbc      = antennas(valid_tx_ant) > 1;
    caps->capabilities = 0x0020 | 0x0040 | 0x0002 | 0x000C | 0x0100 | (caps->tx_stbc ? 0x0080 : 0);
    caps->ampdu        = 0x14 | 0x03;
    caps->mcs[0]       = 0xFF;
    caps->mcs[12]      = 0x01;  // TX MCS Set Defined: what it sends is what it receives.

    // iwx_mimo_enabled(): MCS 8 to 15 when two of the antennas receive.
    caps->mimo =
        !nvm->mimo_disabled && ((valid_rx_ant & IWX_ANT_AB) == IWX_ANT_AB || (valid_rx_ant & IWX_ANT_BC) == IWX_ANT_BC);

    if(caps->mimo) caps->mcs[1] = 0xFF;

    return true;
}

bool iwx_he_capabilities(const iwx_nvm *nvm, const iwx_ht_caps *ht, uint8_t valid_tx_ant, bool uhb,
                         const iwx_channel *channels, unsigned count, iwx_he_caps *caps)
{
    memset(caps, 0, sizeof(*caps));

    if(!nvm->he || !ht->ht) return false;

    bool w160 = false;

    for(unsigned i = 0; i < count; i++)
        if(channels[i].mhz >= IWX_MHZ_5GHZ && !(channels[i].flags & IWX_CHANNEL_NO_160MHZ)) w160 = true;

    caps->he   = true;
    caps->mimo = ht->mimo;

    // HE MAC capabilities: a Trigger Frame MAC Padding Duration (B10-B11) of 16 us, the time the firmware needs to
    // answer a trigger frame, such as an access point's MU-BAR asking for the Block Ack of an A-MPDU (D342); without
    // +HTC-HE, TWT or multi-TID aggregation.
    caps->mac[1] = 2 << 2;

    // Channel Width Set: 40 MHz at 2.4 GHz, 40 and 80 MHz at 5 and 6 GHz, 160 when a channel allows it.
    caps->phy[0] = 0x02 | 0x04 | (w160 ? 0x08 : 0);

    // LDPC Coding In Payload (B13), HE SU PPDU With 1x HE-LTF And 0.8 us GI (B14).
    caps->phy[1] = 0x20 | 0x40;

    // STBC Rx up to 80 MHz (B19), and Tx (B18) with two sending antennas.
    caps->phy[2] = 0x08 | (antennas(valid_tx_ant) > 1 ? 0x04 : 0);

    // Nominal Packet Padding (B78-B79) of 16 us: without PPE thresholds, the most a receiver may need.
    caps->phy[9] = 2 << 6;

    // HE-MCS 0 to 11 of one stream, and of two with MIMO; 2 bits a number of streams, 3 for none.
    uint16_t map = caps->mimo ? 0xFFFA : 0xFFFE;

    caps->mcs[0] = caps->mcs[1] = map;
    caps->mcs[2] = caps->mcs[3] = w160 ? map : 0xFFFF;
    caps->mcs[4] = caps->mcs[5] = 0xFFFF;

    // At 6 GHz: Minimum MPDU Start Spacing and Maximum A-MPDU Length Exponent as 802.11n's A-MPDU parameters, Maximum
    // MPDU Length of 3895 bytes (0), SM Power Save disabled (3).
    if(uhb) caps->band_6ghz = (uint16_t)((ht->ampdu >> 2 & 0x07) | (ht->ampdu & 0x03) << 3 | 0 << 6 | 3 << 9);

    return true;
}

bool iwx_vht_capabilities(const iwx_nvm *nvm, const iwx_ht_caps *ht, uint8_t valid_tx_ant, iwx_vht_caps *caps)
{
    memset(caps, 0, sizeof(*caps));

    if(!nvm->vht || !ht->ht) return false;

    // iwx_attach(): MPDUs of 3895 bytes (0), A-MPDUs of 1 MiB (7 in B23-B25), short GI at 80 MHz (B5); without its
    // 160 MHz (B2) and short GI at 160 MHz (B6). iwx_setup_vht_rates(): RX STBC of one stream (B8), TX STBC (B7) with
    // two sending antennas, else the TX antenna pattern (B29), the RX one (B28) with one antenna receiving.
    caps->vht = true;
    caps->capabilities =
        7u << 23 | 0x20 | 1u << 8 | (antennas(valid_tx_ant) > 1 ? 0x80 : 1u << 29) | (ht->mimo ? 0 : 1u << 28);

    // VHT-MCS 0 to 9 (2) of one stream, and of two with MIMO; none (3) of the others.
    caps->mcs = ht->mimo ? 0xFFFA : 0xFFFE;
    return true;
}