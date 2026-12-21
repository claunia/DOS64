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
 * @file port.c
 * @brief RTW88.SYS: port 0's settings, for a scan and for a station of a network joined: the receive configuration,
 * the receive filters, the network type, the beacons' control, and the EDCA parameters of a station without QoS.
 *
 * Ported from Linux's rtw88 (mac80211.c's rtw_ops_add_interface(), rtw_ops_configure_filter() and __rtw_conf_tx(),
 * main.c's rtw_vif_assoc_changed() and rtw_vif_port_config(); by Realtek, BSD-3-Clause), with mac80211's defaults for
 * a station of a network without QoS (ieee80211_set_wmm_default()), and the network's own, rtw_aifsn_to_aifs()'s.
 */

#include "rtw88.h"

/// The receive configuration (REG_RCR).
#define RCR_CBSSID_BCN  (1u << 7)
#define RCR_CBSSID_DATA (1u << 6)
#define RCR_AAP         (1u << 0)

/// Port 0's network type (enum rtw_net_type), and its beacons' control (REG_BCN_CTRL).
#define NET_NO_LINK        0
#define NET_MGD_LINKED     2
#define BCN_EN_FUNCTION    (1u << 3)
#define RX_FILTER_ALL      0xFFFF
#define RX_FILTER1_STATION 0x0FFF  ///< rtw8821c_mac_init()'s WLAN_RX_FILTER1: control frames, less the rest.

/// The EDCA parameters (REG_EDCA_*_PARAM).
#define EDCA_TXOP(n)   (((uint32_t)(n) & 0x7FF) << 16)
#define EDCA_CWMAX(n)  (((uint32_t)(n) & 0x0F) << 12)
#define EDCA_CWMIN(n)  (((uint32_t)(n) & 0x0F) << 8)
#define EDCA_AIFS(n)   ((uint32_t)(n) & 0xFF)
#define SLOT_TIME      9   ///< rtw8821c's WLAN_SLOT_TIME: the short slot.
#define LONG_SLOT_TIME 20  ///< rtw_aifsn_to_aifs()'s without use_short_slot.
#define SIFS_2GHZ      10
#define SIFS_5GHZ      16
#define NOQOS_AIFSN    2   ///< DIFS: SIFS and two slots.
#define NOQOS_ECWMIN   4   ///< aCWmin of 15, OFDM's.
#define NOQOS_ECWMAX   10  ///< aCWmax of 1023.

void rtw88_port_scan(uint32_t rcr, rtw88_port *port)
{
    // FIF_OTHER_BSS and FIF_BCN_PRBRESP_PROMISC, with FIF_CONTROL.
    port->rcr       = (rcr | RCR_AAP) & ~(RCR_CBSSID_BCN | RCR_CBSSID_DATA);
    port->rxfltmap0 = RX_FILTER_ALL;
    port->rxfltmap1 = RX_FILTER_ALL;
    port->rxfltmap2 = RX_FILTER_ALL;
    port->net_type  = NET_NO_LINK;
    port->bcn_ctrl  = BCN_EN_FUNCTION;
}

void rtw88_port_station(uint32_t rcr, rtw88_port *port)
{
    // Neither FIF_OTHER_BSS nor FIF_BCN_PRBRESP_PROMISC nor FIF_CONTROL: the network's beacons and data frames only.
    port->rcr       = (rcr & ~RCR_AAP) | RCR_CBSSID_BCN | RCR_CBSSID_DATA;
    port->rxfltmap0 = RX_FILTER_ALL;
    port->rxfltmap1 = RX_FILTER1_STATION;
    port->rxfltmap2 = RX_FILTER_ALL;
    port->net_type  = NET_MGD_LINKED;
    port->bcn_ctrl  = BCN_EN_FUNCTION;
}

uint32_t rtw88_edca_noqos(bool five_ghz)
{
    unsigned aifs = NOQOS_AIFSN * SLOT_TIME + (five_ghz ? SIFS_5GHZ : SIFS_2GHZ);

    return EDCA_TXOP(0) | EDCA_CWMAX(NOQOS_ECWMAX) | EDCA_CWMIN(NOQOS_ECWMIN) | EDCA_AIFS(aifs);
}

uint32_t rtw88_edca(uint8_t aifsn, uint8_t ecw_min, uint8_t ecw_max, uint16_t txop, bool five_ghz, bool short_slot)
{
    // rtw_aifsn_to_aifs(): the slots after SIFS, in microseconds; the long slot of a network of 802.11b stations.
    unsigned aifs = aifsn * (short_slot ? SLOT_TIME : LONG_SLOT_TIME) + (five_ghz ? SIFS_5GHZ : SIFS_2GHZ);

    return EDCA_TXOP(txop) | EDCA_CWMAX(ecw_max) | EDCA_CWMIN(ecw_min) | EDCA_AIFS(aifs);
}