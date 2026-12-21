// SPDX-License-Identifier: BSD-3-Clause
/*
 * This file is part of DOS64.
 * Copyright (c) 2018-2019 Realtek Corporation.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. Neither the name of the copyright holder nor the names of its
 *    contributors may be used to endorse or promote products derived from
 *    this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
/**
 * @file ra.c
 * @brief RTW88.SYS: the firmware's rate adaptation for the access point, its H2C commands, and its reports.
 *
 * Ported from Linux's rtw88 (main.c's rtw_update_sta_info(), get_rate_id(), get_vht_ra_mask(), rtw_rate_mask_rssi()
 * at its first level and rtw_rate_mask_recover(); fw.c's rtw_fw_send_ra_info(), rtw_fw_media_status_report(),
 * rtw_fw_send_general_info(), rtw_fw_send_phydm_info() and rtw_fw_ra_report_iter(); tx.c's get_highest_ht_tx_rate()
 * and get_highest_vht_tx_rate(); by Realtek, BSD-3-Clause). What mac80211 gives rtw88 of the station, its rates of the
 * band and its HT and VHT capabilities as far as the RTL8821C's own allow, comes from the 802.11 layer's
 * dos64_wifi_peer.
 */

#include <string.h>

#include "ra.h"

/// The rate tables (enum rtw_rate_id).
#define RATEID_BGN_40M_1SS     1
#define RATEID_BGN_20M_1SS     3
#define RATEID_GN_N1SS         5
#define RATEID_BG              6
#define RATEID_G               7
#define RATEID_B_20M           8
#define RATEID_ARFR1_AC_1SS    10
#define RATEID_ARFR2_AC_2G_1SS 11

/// The masks of main.c, of one stream.
#define MASK_CCK           0x0000Fu
#define MASK_OFDM          0x00FF0u
#define MASK_HT_1SS        0xFF000u
#define MASK_VHT_1SS       0x3FF000u
#define MASK_CCK_IN_BG     0x00005u
#define MASK_CCK_IN_HT     0x00005u
#define MASK_OFDM_IN_VHT   0x00010u
#define MASK_OFDM_IN_HT_2G 0x00010u
#define MASK_OFDM_IN_HT_5G 0x00030u

/// The H2C commands (fw.h).
#define H2C_CMD_MEDIA_STATUS_RPT 0x01
#define H2C_CMD_RA_INFO          0x40
#define H2C_PKT_CATEGORY         0x01
#define H2C_PKT_CMD_ID           0xFF
#define H2C_PKT_HDR_SIZE         8
#define H2C_PKT_GENERAL_INFO     0x0D
#define H2C_PKT_PHYDM_INFO       0x11
#define FW_RF_1T1R               4
#define BB_PATH_A                1

/// The capabilities' bits rtw_update_sta_info() reads.
#define HT_CAP_SGI_20       0x0020
#define HT_CAP_SGI_40       0x0040
#define VHT_CAP_SHORT_GI_80 0x00000020u

#define RC_REPORT_SIZE 7  ///< rtw8821c_hw_spec.c2h_ra_report_size.

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/** The bit of a rate of 802.11a, b or g in the RA's mask: its place among the twelve, as rtw88's rate tables order
 * them. */
static int legacy_bit(uint8_t rate)
{
    static const uint8_t legacy[12] = {2, 4, 11, 22, 12, 18, 24, 36, 48, 72, 96, 108};

    for(int i = 0; i < 12; i++)
        if(legacy[i] == (rate & 0x7F)) return i;

    return -1;
}

/** get_rate_id(), for one stream. */
static uint8_t rate_id(uint8_t wireless, uint8_t bw)
{
    switch(wireless)
    {
        case RTW88_WIRELESS_CCK:
            return RATEID_B_20M;
        case RTW88_WIRELESS_OFDM:
            return RATEID_G;
        case RTW88_WIRELESS_CCK | RTW88_WIRELESS_OFDM:
            return RATEID_BG;
        case RTW88_WIRELESS_OFDM | RTW88_WIRELESS_HT:
            return RATEID_GN_N1SS;
        case RTW88_WIRELESS_CCK | RTW88_WIRELESS_OFDM | RTW88_WIRELESS_HT:
            return bw == RTW88_BW_40 ? RATEID_BGN_40M_1SS : RATEID_BGN_20M_1SS;
        case RTW88_WIRELESS_OFDM | RTW88_WIRELESS_VHT:
            return RATEID_ARFR1_AC_1SS;
        case RTW88_WIRELESS_CCK | RTW88_WIRELESS_OFDM | RTW88_WIRELESS_VHT:
            return bw >= RTW88_BW_80 ? RATEID_ARFR1_AC_1SS : RATEID_ARFR2_AC_2G_1SS;
        default:
            return 0;
    }
}

void rtw88_ra_from_peer(const dos64_wifi_peer *peer, rtw88_ra *ra)
{
    bool     five = peer->channel > 14;
    bool     ht   = (peer->flags & DOS64_WIFI_PEER_HT) != 0;
    bool     wide = peer->size >= offsetof(dos64_wifi_peer, wide) + sizeof(peer->wide);
    bool     vht  = ht && wide && (peer->wide.flags & DOS64_WIFI_WIDE_VHT);
    uint32_t mask = 0, supported = 0, backup;

    memset(ra, 0, sizeof(*ra));
    ra->mac_id     = 0;
    ra->init_ra_lv = 1;  // rtw_sta_add()'s, for the first RA_INFO.

    // The width the station uses, as mac80211 gives it in the station's bandwidth.
    ra->bw = !ht || !wide             ? RTW88_BW_20
             : peer->wide.width == 80 ? RTW88_BW_80
             : peer->wide.width == 40 ? RTW88_BW_40
                                      : RTW88_BW_20;

    // The access point's MCS or VHT-MCS received, of one stream: the RTL8821C sends one.
    if(vht)
    {
        unsigned map = peer->wide.vht.rx_mcs & 3;

        mask |= map == 2 ? 0x3FFu << 12 : map == 1 ? 0x1FFu << 12 : map == 0 ? 0x0FFu << 12 : 0;
        ra->vht = true;
    }
    else if(ht)
        mask |= (uint32_t)peer->ht.mcs[0] << 12;

    mask &= MASK_VHT_1SS | MASK_HT_1SS;

    // The legacy rates both have, of the band: at 5 GHz, OFDM's, which are the twelve's last eight.
    for(unsigned i = 0; i < peer->rate_count && i < sizeof(peer->rates); i++)
    {
        int bit = legacy_bit(peer->rates[i]);

        if(bit >= 0 && !(five && bit < 4)) supported |= 1u << bit;
    }

    mask |= supported;
    backup = mask;

    if(five)
    {
        if(vht)
        {
            mask &= MASK_VHT_1SS | MASK_OFDM_IN_VHT;
            ra->wireless = RTW88_WIRELESS_OFDM | RTW88_WIRELESS_VHT;
        }
        else if(ht)
        {
            mask &= MASK_HT_1SS | MASK_OFDM_IN_HT_5G;
            ra->wireless = RTW88_WIRELESS_OFDM | RTW88_WIRELESS_HT;
        }
        else
            ra->wireless = RTW88_WIRELESS_OFDM;
    }
    else if(ht)
    {
        mask &= MASK_HT_1SS | MASK_CCK_IN_HT | MASK_OFDM_IN_HT_2G;
        ra->wireless = RTW88_WIRELESS_CCK | RTW88_WIRELESS_OFDM | RTW88_WIRELESS_HT;
    }
    else if(supported <= MASK_CCK)
        ra->wireless = RTW88_WIRELESS_CCK;
    else
    {
        mask &= MASK_OFDM | MASK_CCK_IN_BG;
        ra->wireless = RTW88_WIRELESS_CCK | RTW88_WIRELESS_OFDM;
    }

    // The short guard interval of the width used, as mac80211 leaves the access point's where the device has it too.
    if(ra->bw == RTW88_BW_80)
        ra->sgi = vht && (peer->wide.vht.capabilities & VHT_CAP_SHORT_GI_80);
    else if(ra->bw == RTW88_BW_40)
        ra->sgi = ht && (peer->ht.capabilities & HT_CAP_SGI_40);
    else
        ra->sgi = ht && (peer->ht.capabilities & HT_CAP_SGI_20);

    // rtw_rate_mask_rssi() at the first RSSI level takes every rate; rtw_rate_mask_recover() gives the access point's
    // own back when the band's masks left none.
    if((mask & ~(MASK_CCK | MASK_OFDM)) == 0) mask |= backup & ~(MASK_CCK | MASK_OFDM);

    if(mask == 0) mask |= backup & (MASK_CCK | MASK_OFDM);

    ra->mask    = mask;
    ra->rate_id = rate_id(ra->wireless, ra->bw);

    // The RTL8821C has neither TX STBC nor RX LDPC, which mac80211 then takes out of the access point's capabilities.
    ra->stbc = false;
    ra->ldpc = false;

    // get_highest_vht_tx_rate() and get_highest_ht_tx_rate(), for one stream, else 802.11b or g's fastest.
    if(vht)
    {
        unsigned map = peer->wide.vht.tx_mcs & 3;

        ra->highest = map == 0   ? RTW88_RATE_VHT1SS_MCS0 + 7
                      : map == 1 ? RTW88_RATE_VHT1SS_MCS0 + 8
                                 : RTW88_RATE_VHT1SS_MCS9;
    }
    else if(ht)
        ra->highest = RTW88_RATE_MCS7;
    else if(supported <= MASK_CCK)
        ra->highest = RTW88_RATE_11M;
    else
        ra->highest = RTW88_RATE_54M;
}

void rtw88_h2c_ra_info(const rtw88_ra *ra, bool reset, uint8_t h2c[RTW88_H2C_SIZE])
{
    // Disabling the power training, as rtw_fw_send_ra_info() always does.
    uint32_t w0 = H2C_CMD_RA_INFO | (uint32_t)ra->mac_id << 8 | (uint32_t)(ra->rate_id & 0x1F) << 16 |
                  (uint32_t)(ra->init_ra_lv & 3) << 21 | (uint32_t)ra->sgi << 23 | (uint32_t)(ra->bw & 3) << 24 |
                  (uint32_t)ra->ldpc << 26 | (uint32_t)!reset << 27 | (uint32_t)ra->vht << 28 | 1u << 30;

    put32(h2c, w0);
    put32(h2c + 4, ra->mask);
}

void rtw88_h2c_media_status(uint8_t mac_id, bool connect, uint8_t h2c[RTW88_H2C_SIZE])
{
    put32(h2c, H2C_CMD_MEDIA_STATUS_RPT | (uint32_t)connect << 8 | (uint32_t)mac_id << 16);
    put32(h2c + 4, 0);
}

/** rtw_h2c_pkt_set_header(), with the packet's sequence number and its length. */
static void h2c_packet(uint8_t pkt[RTW88_H2C_PKT_SIZE], uint8_t sub_id, uint16_t seq, uint16_t total)
{
    memset(pkt, 0, RTW88_H2C_PKT_SIZE);
    put32(pkt, H2C_PKT_CATEGORY | H2C_PKT_CMD_ID << 8 | (uint32_t)sub_id << 16);
    put32(pkt + 4, total | (uint32_t)seq << 16);
}

void rtw88_h2c_general_info(uint16_t seq, uint8_t fw_tx_boundary, uint8_t pkt[RTW88_H2C_PKT_SIZE])
{
    h2c_packet(pkt, H2C_PKT_GENERAL_INFO, seq, H2C_PKT_HDR_SIZE + 4);
    put32(pkt + 8, (uint32_t)fw_tx_boundary << 16);
}

void rtw88_h2c_phydm_info(uint16_t seq, uint8_t rfe_option, uint8_t cut, uint8_t pkt[RTW88_H2C_PKT_SIZE])
{
    h2c_packet(pkt, H2C_PKT_PHYDM_INFO, seq, H2C_PKT_HDR_SIZE + 8);
    put32(pkt + 8,
          rfe_option | FW_RF_1T1R << 8 | (uint32_t)cut << 16 | (uint32_t)BB_PATH_A << 24 | (uint32_t)BB_PATH_A << 28);
}

bool rtw88_c2h_ra_report(const uint8_t *c2h, uint32_t length, uint8_t bw, rtw88_ra_report *report)
{
    // Its ID and sequence number, then the report, of the length rtw_fw_c2h_cmd_handle() gives it.
    if(length < 2 + RC_REPORT_SIZE || c2h[0] != RTW88_C2H_RA_RPT) return false;

    const uint8_t *p = c2h + 2;

    report->rate   = p[0] & 0x7F;
    report->sgi    = (p[0] & 0x80) != 0;
    report->mac_id = p[1];
    report->ratio  = p[5];
    report->bw     = p[6] <= RTW88_BW_80 ? p[6] : bw;
    return true;
}

/// cfg80211_calculate_bitrate()'s rates of one stream, in kbit/s: HT's MCS and VHT's, at 20, 40 and 80 MHz, with the
/// long and the short guard interval.
static const uint32_t rates_20[2][10] = {
    {6500, 13000, 19500, 26000, 39000, 52000, 58500, 65000, 78000, 86700},
    {7200, 14400, 21700, 28900, 43300, 57800, 65000, 72200, 86700, 96300},
};
static const uint32_t rates_40[2][10] = {
    {13500, 27000, 40500, 54000, 81000, 108000, 121500, 135000, 162000, 180000},
    {15000, 30000, 45000, 60000, 90000, 120000, 135000, 150000, 180000, 200000},
};
static const uint32_t rates_80[2][10] = {
    {29300, 58500, 87800, 117000, 175500, 234000, 263300, 292500, 351000, 390000},
    {32500, 65000, 97500, 130000, 195000, 260000, 292500, 325000, 390000, 433300},
};
static const uint32_t legacy_kbps[12] = {1000, 2000, 5500, 11000, 6000, 9000, 12000, 18000, 24000, 36000, 48000, 54000};

bool rtw88_rate_info(uint8_t rate, bool sgi, uint8_t bw, dos64_wifi_rate *info)
{
    memset(info, 0, sizeof(*info));

    if(rate <= RTW88_RATE_54M)
    {
        info->kbps = legacy_kbps[rate];
        info->mcs  = DOS64_WIFI_NO_MCS;
        return true;
    }

    unsigned mcs;

    if(rate >= RTW88_RATE_MCS0 && rate <= RTW88_RATE_MCS7)
        mcs = rate - RTW88_RATE_MCS0;
    else if(rate >= RTW88_RATE_VHT1SS_MCS0 && rate <= RTW88_RATE_VHT1SS_MCS9)
    {
        mcs = rate - RTW88_RATE_VHT1SS_MCS0;
        info->flags |= DOS64_WIFI_RATE_VHT;
        info->nss = 1;
    }
    else
        return false;

    const uint32_t (*table)[10] = bw == RTW88_BW_80 ? rates_80 : bw == RTW88_BW_40 ? rates_40 : rates_20;

    info->kbps = table[sgi ? 1 : 0][mcs];
    info->mcs  = (uint8_t)mcs;
    info->flags |= (uint8_t)((sgi ? DOS64_WIFI_RATE_SHORT_GI : 0) | (bw == RTW88_BW_40 ? DOS64_WIFI_RATE_40MHZ : 0) |
                             (bw == RTW88_BW_80 ? DOS64_WIFI_RATE_80MHZ : 0));
    return true;
}

const char *rtw88_rate_name(uint8_t rate, char *buffer, size_t size)
{
    static const char *const legacy[12] = {"1M",  "2M",  "5.5M", "11M", "6M",  "9M",
                                           "12M", "18M", "24M",  "36M", "48M", "54M"};
    char                     text[16];
    size_t                   n = 0;

    if(rate <= RTW88_RATE_54M) return legacy[rate];

    // Built by hand: the host's tests and the kernel's driver share no formatting function.
    const char *prefix;
    unsigned    number;

    if(rate >= RTW88_RATE_MCS0 && rate < RTW88_RATE_VHT1SS_MCS0)
    {
        prefix = "MCS";
        number = rate - RTW88_RATE_MCS0;
    }
    else
    {
        prefix = "VHT-MCS";
        number = (rate - RTW88_RATE_VHT1SS_MCS0) % 10;
    }

    while(*prefix && n < sizeof(text) - 4) text[n++] = *prefix++;

    if(number >= 10) text[n++] = (char)('0' + number / 10);

    text[n++] = (char)('0' + number % 10);

    if(rate >= RTW88_RATE_VHT1SS_MCS0)
    {
        unsigned nss = (rate - RTW88_RATE_VHT1SS_MCS0) / 10 + 1;

        text[n++] = '/';
        text[n++] = (char)('0' + nss);
    }

    text[n] = 0;

    if(!size) return "";

    size_t i = 0;

    for(; i + 1 < size && text[i]; i++) buffer[i] = text[i];

    buffer[i] = 0;
    return buffer;
}