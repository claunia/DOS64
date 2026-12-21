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
 * @file ra.h
 * @brief RTW88.SYS's side of the access point once associated, which the host's unit tests compile: the firmware's
 * rate adaptation (RA) for it, from the dos64_wifi_peer the 802.11 layer gives, the H2C commands that tell the
 * firmware of it, and the rate the firmware's RA reports tell.
 *
 * Ported from Linux's rtw88 (main.c's rtw_update_sta_info(), get_rate_id(), get_vht_ra_mask() and the RA masks,
 * fw.c's rtw_fw_send_ra_info(), rtw_fw_media_status_report(), rtw_fw_send_general_info(), rtw_fw_send_phydm_info()
 * and rtw_fw_ra_report_iter(), tx.c's get_highest_ht_tx_rate() and get_highest_vht_tx_rate(); by Realtek,
 * "GPL-2.0 OR BSD-3-Clause", taken under BSD-3-Clause), for the RTL8821C's one stream.
 */

#ifndef RTW88_RA_H
#define RTW88_RA_H

#include <dos64/driver.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "rtw88.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define RTW88_H2C_SIZE     8   ///< An H2C command through the HMEBOX registers.
#define RTW88_H2C_PKT_SIZE 32  ///< An H2C packet through the H2C queue.

/// The wireless modes the RA is given (enum rtw_wireless_set).
#define RTW88_WIRELESS_CCK  0x01
#define RTW88_WIRELESS_OFDM 0x02
#define RTW88_WIRELESS_HT   0x04
#define RTW88_WIRELESS_VHT  0x08

    /** What the firmware's RA is told of a station (struct rtw_sta_info's). */
    typedef struct
    {
        uint8_t  mac_id;
        uint8_t  rate_id;   ///< Its rate table (RTW_RATEID_*).
        uint8_t  wireless;  ///< RTW88_WIRELESS_*.
        uint8_t  bw;        ///< RTW88_BW_*.
        uint8_t  init_ra_lv;
        bool     sgi, ldpc, stbc, vht;
        uint32_t mask;     ///< Its rates: bits 0-3 CCK's, 4-11 OFDM's, 12-19 MCS 0 to 7, or 12-21 VHT-MCS 0 to 9.
        uint8_t  highest;  ///< The rate data starts at (RTW88_RATE_*), as rtw_tx_data_pkt_info_update() chooses it.
    } rtw88_ra;

    /**
     * The RA of the access point @p peer, MAC ID 0, as rtw_sta_add() and rtw_update_sta_info() make it for the one
     * stream of the RTL8821C, which neither sends STBC nor receives LDPC: the legacy rates both have, its MCS or
     * VHT-MCS received of one stream, the masks of the wireless modes of its band, the width the station uses, the
     * short guard interval of that width when the access point takes it, and the rate table of all these.
     */
    void rtw88_ra_from_peer(const dos64_wifi_peer *peer, rtw88_ra *ra);

    /** H2C_CMD_RA_INFO, as rtw_fw_send_ra_info() builds it: @p reset for a new mask, as when the station is added. */
    void rtw88_h2c_ra_info(const rtw88_ra *ra, bool reset, uint8_t h2c[RTW88_H2C_SIZE]);

    /** H2C_CMD_MEDIA_STATUS_RPT: MAC ID @p mac_id connected or not. */
    void rtw88_h2c_media_status(uint8_t mac_id, bool connect, uint8_t h2c[RTW88_H2C_SIZE]);

    /** H2C_PKT_GENERAL_INFO, packet @p seq: the firmware's TX buffer, @p fw_tx_boundary pages past the boundary. */
    void rtw88_h2c_general_info(uint16_t seq, uint8_t fw_tx_boundary, uint8_t pkt[RTW88_H2C_PKT_SIZE]);

    /** H2C_PKT_PHYDM_INFO, packet @p seq: the RFE option, one path (FW_RF_1T1R), the cut, path A both ways. */
    void rtw88_h2c_phydm_info(uint16_t seq, uint8_t rfe_option, uint8_t cut, uint8_t pkt[RTW88_H2C_PKT_SIZE]);

/// The firmware's reports (enum rtw_c2h_cmd_id).
#define RTW88_C2H_RA_RPT 0x0C

    /** A report of the RA (struct rtw_c2h_ra_rpt): the rate the firmware sends at for a MAC ID. */
    typedef struct
    {
        uint8_t mac_id;
        uint8_t rate;  ///< RTW88_RATE_*.
        bool    sgi;
        uint8_t bw;     ///< RTW88_BW_*; the station's when the report does not tell.
        uint8_t ratio;  ///< ra_ratio, as the firmware gives it.
    } rtw88_ra_report;

    /**
     * Reads the firmware's report @p c2h, from its ID, of @p length bytes: true for an RA report of the 7 bytes the
     * RTL8821C's are, as rtw_fw_ra_report_handle() takes it, @p bw the width when the report has none.
     */
    bool rtw88_c2h_ra_report(const uint8_t *c2h, uint32_t length, uint8_t bw, rtw88_ra_report *report);

    /**
     * The rate of descriptor rate @p rate (RTW88_RATE_*) at @p sgi and width @p bw, as cfg80211_calculate_bitrate()
     * reckons it, in a dos64_wifi_rate: kbit/s, the MCS or VHT-MCS of one stream, and the flags. false for a rate of
     * more streams, which the RTL8821C does not send.
     */
    bool rtw88_rate_info(uint8_t rate, bool sgi, uint8_t bw, dos64_wifi_rate *info);

    /** The name of a descriptor rate, for the log: "54M", "MCS7", "VHT1SS-MCS9". */
    const char *rtw88_rate_name(uint8_t rate, char *buffer, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // RTW88_RA_H