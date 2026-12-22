// SPDX-License-Identifier: BSD-3-Clause
/*
 * This file is part of DOS64.
 * Copyright (C) 2012-2014, 2018-2022, 2024-2025 Intel Corporation.
 * Copyright (C) 2017 Intel Deutschland GmbH.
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
 * @file iwlapi.h
 * @brief The firmware's HE station context, STA_HE_CTXT_CMD, its data path's monitor notification, and its scan's
 * 6 GHz flags, which OpenBSD's if_iwxreg.h does not define.
 *
 * Taken from Linux's iwlwifi firmware API headers, fw/api/datapath.h (the command's ID, MONITOR_NOTIF and struct
 * iwl_datapath_monitor_notif), fw/api/mac.h (struct iwl_he_sta_context_cmd_v1 and _v2, and enum
 * iwl_he_sta_ctxt_flags), fw/api/scan.h (the 6 GHz flags of enum iwl_umac_scan_general_flags_v2, enum
 * iwl_umac_scan_general_params_flags2 and the IWL_UHB_CHAN_CFG_FLAG_* of the channels), fw/api/rx.h (enum
 * iwl_rx_mpdu_mac_phy_band) and fw/file.h (the scan's capabilities of enum iwl_ucode_tlv_capa), by Intel,
 * "GPL-2.0 OR BSD-3-Clause", taken under BSD-3-Clause, with iwx's IWX_ prefix (D306). Only those API headers were
 * read, not iwlwifi's driver.
 */

#ifndef IWX_IWLAPI_H
#define IWX_IWLAPI_H

#include <stdint.h>

#include "iwxreg.h"

/** STA_HE_CTXT_CMD, of IWX_DATA_PATH_GROUP: the firmware is told the station is an HE access point's. */
#define IWX_STA_HE_CTXT_CMD 0x07

/**
 * MONITOR_NOTIF, of IWX_DATA_PATH_GROUP: the data path's monitoring, struct iwx_datapath_monitor_notif. The AX210's
 * firmware sent it on a station of 40 MHz at 2.4 GHz whose frames had stopped going (D342).
 */
#define IWX_MONITOR_NOTIF 0xF4

/// enum iwl_datapath_monitor_notif_type.
#define IWX_DP_MON_NOTIF_TYPE_EXT_CCA 0  ///< The extension channel's clear channel assessment: the secondary is busy.

/** struct iwl_datapath_monitor_notif (MONITOR_NTF_API_S_VER_1). */
struct iwx_datapath_monitor_notif
{
    uint32_t type;     ///< IWX_DP_MON_NOTIF_TYPE_*.
    uint8_t  link_id;  ///< The MAC's link: the MAC context's ID on a firmware without links.
    uint8_t  reserved[3];
} __attribute__((packed));

/// enum iwl_he_sta_ctxt_flags.
#define IWX_STA_CTXT_HE_REF_BSSID_VALID      (1u << 4)
#define IWX_STA_CTXT_HE_BSS_COLOR_DIS        (1u << 5)
#define IWX_STA_CTXT_HE_PARTIAL_BSS_COLOR    (1u << 6)
#define IWX_STA_CTXT_HE_32BIT_BA_BITMAP      (1u << 7)
#define IWX_STA_CTXT_HE_PACKET_EXT           (1u << 8)
#define IWX_STA_CTXT_HE_TRIG_RND_ALLOC       (1u << 9)
#define IWX_STA_CTXT_HE_CONST_TRIG_RND_ALLOC (1u << 10)
#define IWX_STA_CTXT_HE_ACK_ENABLED          (1u << 11)
#define IWX_STA_CTXT_HE_MU_EDCA_CW           (1u << 12)
#define IWX_STA_CTXT_HE_NIC_NOT_ACK_ENABLED  (1u << 13)
#define IWX_STA_CTXT_HE_RU_2MHZ_BLOCK        (1u << 14)
#define IWX_STA_CTXT_HE_NDP_FEEDBACK_ENABLED (1u << 15)

/// enum iwl_he_pkt_ext_constellations: a QAM threshold of the packet extension.
#define IWX_HE_PKT_EXT_BPSK    0
#define IWX_HE_PKT_EXT_1024QAM 5
#define IWX_HE_PKT_EXT_NONE    7

#define IWX_HE_MAX_SUPP_NSS          MAX_HE_SUPP_NSS                  ///< if_iwxreg.h's: SISO and MIMO2,
#define IWX_HE_MAX_CHANNEL_BW_INDX_1 MAX_CHANNEL_BW_INDX_API_D_VER_2  ///< 20, 40, 80 and 160 MHz.

// struct iwx_he_pkt_ext_v1 (iwl_he_pkt_ext_v1) and struct iwx_he_backoff_conf are if_iwxreg.h's, of the same layout.

/** struct iwl_he_sta_context_cmd_v1 (STA_CONTEXT_DOT11AX_API_S_VER_1). */
struct iwx_he_sta_context_cmd_v1
{
    uint8_t  sta_id;
    uint8_t  tid_limit;  ///< 1: multi-TID aggregation not supported.
    uint8_t  reserved1;
    uint8_t  reserved2;
    uint32_t flags;  ///< IWX_STA_CTXT_HE_*.

    // Of the Multiple BSSID element.
    uint8_t  ref_bssid_addr[6];
    uint16_t reserved0;

    // Of the HE Capabilities element.
    uint32_t htc_flags;
    uint8_t  frag_flags;
    uint8_t  frag_level;
    uint8_t  frag_max_num;
    uint8_t  frag_min_size;

    // Of the PPE thresholds.
    struct iwx_he_pkt_ext_v1 pkt_ext;

    // Of the HE Operation element.
    uint8_t  bss_color;
    uint8_t  htc_trig_based_pkt_ext;  ///< The default PE duration, in 4 us units.
    uint16_t frame_time_rts_th;       ///< The TXOP duration RTS threshold, in 32 us units.

    // Of the random access parameter set.
    uint8_t  rand_alloc_ecwmin;
    uint8_t  rand_alloc_ecwmax;
    uint16_t reserved3;

    // Of the MU EDCA Parameter Set element, by AC_BK, AC_BE, AC_VI, AC_VO.
    struct iwx_he_backoff_conf trig_based_txf[4];
} __attribute__((packed));

/** struct iwl_he_sta_context_cmd_v2 (STA_CONTEXT_DOT11AX_API_S_VER_2): version 1, and the multiple BSSID set's. */
struct iwx_he_sta_context_cmd_v2
{
    struct iwx_he_sta_context_cmd_v1 v1;
    uint8_t                          max_bssid_indicator;
    uint8_t                          bssid_index;
    uint8_t                          ema_ap;
    uint8_t                          profile_periodicity;
    uint8_t                          bssid_count;
    uint8_t                          reserved4[3];
} __attribute__((packed));

/// enum iwl_umac_scan_general_flags_v2's flags past if_iwxreg.h's (D345).
#define IWX_UMAC_SCAN_GEN_FLAGS_V2_6GHZ_PASSIVE_SCAN \
    (1u << 13)  ///< The firmware listens on 6 GHz's preferred scanning channels too, though none is enabled.

/// enum iwl_umac_scan_general_params_flags2.
#define IWX_UMAC_SCAN_GEN_PARAMS_FLAGS2_DONT_TOGGLE_ANT (1u << 2)  ///< The antenna of the scan before.

/// The flags of a 6 GHz channel of the scan, past its bitmaps of BSSIDs (bits 0-15) and short SSIDs (bits 16-19).
#define IWX_UHB_CHAN_CFG_FLAG_UNSOLICITED_PROBE_RES (1u << 24)
#define IWX_UHB_CHAN_CFG_FLAG_PSC_CHAN_NO_LISTEN    (1u << 25)
#define IWX_UHB_CHAN_CFG_FLAG_FORCE_PASSIVE         (1u << 26)

/** A scan channel's psd_20 of SCAN_CHANNEL_CONFIG_API_S_VER_5: no power spectral density known. */
#define IWX_SCAN_PSD_RESERVED 0x80

/** enum iwl_rx_mpdu_mac_phy_band: an RX_MPDU's band, IWX_PHY_BAND_*, in mac_phy_idx's top bits. */
#define IWX_RX_MPDU_MAC_PHY_BAND_BAND_MASK  0xC0
#define IWX_RX_MPDU_MAC_PHY_BAND_BAND_SHIFT 6

/// enum iwl_ucode_tlv_capa's capabilities of the scan.
#define IWX_UCODE_TLV_CAPA_HIDDEN_6GHZ_SCAN     59   ///< Hidden networks' SSIDs in a 6 GHz scan.
#define IWX_UCODE_TLV_CAPA_PSC_CHAN_SUPPORT     98   ///< 6 GHz's preferred scanning channels.
#define IWX_UCODE_TLV_CAPA_SCAN_DONT_TOGGLE_ANT 111  ///< DONT_TOGGLE_ANT.

#endif  // IWX_IWLAPI_H