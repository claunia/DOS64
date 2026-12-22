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
 * @file cmd.c
 * @brief IWX.SYS: the firmware commands that put the device on a channel, listening, and the TX command of a frame.
 *
 * Ported from OpenBSD's if_iwx.c 1.230: iwx_phy_ctxt_cmd_v3_v4() and iwx_phy_ctxt_cmd_uhb_v3_v4() with
 * iwx_get_vht_ctrl_pos() for channels of 20 to 160 MHz, iwx_phy_send_rlc(), iwx_mac_ctxt_cmd_common(),
 * iwx_mac_ctxt_cmd_fill_sta() and iwx_mac_ctxt_cmd() in monitor mode and for a station, iwx_ack_rates(),
 * iwx_binding_cmd(), iwx_add_sta_cmd() for the monitor's station and for the access point's, iwx_rm_sta_cmd(),
 * iwx_drain_sta() and iwx_flush_sta_tids(), iwx_enable_txq()'s and iwx_disable_txq()'s commands,
 * iwx_schedule_session_protection() and iwx_unprotect_session(), iwx_rs_init_v3() and iwx_rs_init_v4() with
 * iwx_rs_ht_rates() for a non-HT node and an HT one, iwx_allow_mcast(), iwx_set_pslevel() at level 0,
 * iwx_fill_sf_command(), iwx_tx_fill_cmd() and iwx_tx() for frames sent at a legacy rate or at the firmware's rate
 * scaling, encrypted by the firmware when it has their key, and iwx_mld_set_sta_key_cmd(), iwx_add_sta_key_cmd() and
 * iwx_delete_key()'s command for the CCMP keys the 802.11 layer gives (D313), without the management frame protection
 * iwx asks of the firmware, which is the layer's (D298). Each builds the command's bytes, which iwx.c sends.
 *
 * Where net80211's node gave iwx the access point's parameters, iwx_bss gives them, from its frames (rx.c), and from
 * what the 802.11 layer tells of an 802.11n or QoS connection (D297): the access point's HT capabilities and
 * protection, and WMM's EDCA parameters. Without WMM the EDCA parameters are those of IEEE 802.11-2020, Table 9-155,
 * which net80211 uses then. The ack rates' bitmaps count the rates of the 11b and 11a sets in order, as
 * TLC_MNG_CONFIG's do: iwx's iwx_ack_rates() counts them in its own table, where MIMO rates come between them.
 *
 * The channel is a frequency, its band the firmware's IWX_PHY_BAND_6 at 6 GHz, which the PHY context takes in the
 * channel information of the ultra high band's firmware, and the width the 802.11 layer chose (D305, D306): 40 MHz of
 * 802.11n, or 80 and 160 MHz of 802.11ax at 6 GHz, as iwx_phy_ctxt_cmd_uhb_v3_v4() does for 802.11ac's. OpenBSD's iwx
 * has no 802.11ax: its station is told of an HE node by TLC_MNG_CONFIG's IWX_TLC_MNG_MODE_HE, with the HE-MCS of each
 * number of streams in the HT rates' places by width, as the firmware's API defines them, and the 160 MHz FAT_EN of
 * ADD_STA; between the two goes STA_HE_CTXT_CMD, the HE station context, whose structures iwlapi.h takes from Linux's
 * iwlwifi API headers under BSD-3-Clause (D306).
 */

#include <string.h>

#include "iwx.h"

static void set_command(iwx_command *c, uint32_t id, const void *data, size_t length)
{
    c->id     = id;
    c->length = (uint16_t)length;
    memcpy(c->data, data, length);
}

static bool is_2ghz(unsigned mhz) { return mhz < IWX_MHZ_5GHZ; }

void iwx_chandef_info(const iwx_chandef *def, uint8_t *width, uint8_t *ctrl_pos)
{
    // iwx_get_vht_ctrl_pos(): the primary channel's distance from the centre, in channel numbers.
    int offset = ((int)def->mhz - (int)def->center_mhz) / 5;

    *ctrl_pos = IWX_PHY_VHT_CTRL_POS_1_BELOW;

    switch(def->width)
    {
        case 160:
            *width = IWX_PHY_VHT_CHANNEL_MODE160;
            break;
        case 80:
            *width = IWX_PHY_VHT_CHANNEL_MODE80;
            break;
        case 40:
            *width = IWX_PHY_VHT_CHANNEL_MODE40;
            break;
        default:
            *width = IWX_PHY_VHT_CHANNEL_MODE20;
            return;
    }

    switch(offset)
    {
        case -14:
            *ctrl_pos = IWX_PHY_VHT_CTRL_POS_4_BELOW;
            break;
        case -10:
            *ctrl_pos = IWX_PHY_VHT_CTRL_POS_3_BELOW;
            break;
        case -6:
            *ctrl_pos = IWX_PHY_VHT_CTRL_POS_2_BELOW;
            break;
        case 2:
            *ctrl_pos = IWX_PHY_VHT_CTRL_POS_1_ABOVE;
            break;
        case 6:
            *ctrl_pos = IWX_PHY_VHT_CTRL_POS_2_ABOVE;
            break;
        case 10:
            *ctrl_pos = IWX_PHY_VHT_CTRL_POS_3_ABOVE;
            break;
        case 14:
            *ctrl_pos = IWX_PHY_VHT_CTRL_POS_4_ABOVE;
            break;
        default:
            *ctrl_pos = IWX_PHY_VHT_CTRL_POS_1_BELOW;
            break;
    }
}

void iwx_bss_set_width(iwx_bss *bss, unsigned mhz, unsigned width, unsigned center_mhz)
{
    // The width the PHY context takes: 40 MHz of 802.11n, 80 of 802.11ac, 160 of 802.11ax.
    if(!bss->he && !bss->vht && !bss->ht) width = 20;

    if(!bss->he && !bss->vht && width > 40) width = 40;

    if(!bss->he && width > 80) width = 80;

    if(width != 40 && width != 80 && width != 160) width = 20;

    // A centre that is not the width's from the primary channel is not one: 20 MHz, as iwx_get_vht_ctrl_pos() would
    // take it for the first position.
    int offset = (int)mhz - (int)center_mhz;

    if(offset < 0) offset = -offset;

    if(width > 20 && (!center_mhz || offset > (int)width / 2 - 10 || offset % 20 != 10)) width = 20;

    bss->width      = (uint16_t)width;
    bss->center_mhz = (uint16_t)(width == 20 ? mhz : center_mhz);
}

bool iwx_bss_narrow(iwx_bss *bss, unsigned mhz)
{
    bool wide = bss->width > 20;

    bss->width      = 20;
    bss->center_mhz = (uint16_t)mhz;
    return wide;
}

void iwx_build_rx_ba(iwx_command *c, bool baid_cmd, int baid_version, bool start, uint8_t tid, uint16_t ssn,
                     uint16_t window, uint8_t baid)
{
    if(baid_cmd)
    {
        struct iwx_rx_baid_cfg_cmd cmd;

        memset(&cmd, 0, sizeof(cmd));

        if(start)
        {
            cmd.action            = IWX_RX_BAID_ACTION_ADD;
            cmd.alloc.sta_id_mask = 1u << IWX_STATION_ID;
            cmd.alloc.tid         = tid;
            cmd.alloc.ssn         = ssn;
            cmd.alloc.win_size    = window;
        }
        else
        {
            cmd.action = IWX_RX_BAID_ACTION_REMOVE;

            if(baid_version == 1)
                cmd.remove_v1.baid = baid;
            else
            {
                cmd.remove.sta_id_mask = 1u << IWX_STATION_ID;
                cmd.remove.tid         = tid;
            }
        }

        set_command(c, IWX_WIDE_ID(IWX_DATA_PATH_GROUP, IWX_RX_BAID_ALLOCATION_CONFIG_CMD), &cmd, sizeof(cmd));
        return;
    }

    struct iwx_add_sta_cmd cmd;

    memset(&cmd, 0, sizeof(cmd));
    cmd.sta_id         = IWX_STATION_ID;
    cmd.mac_id_n_color = IWX_FW_CMD_ID_AND_COLOR(IWX_MAC_ID, IWX_COLOR);
    cmd.add_modify     = IWX_STA_MODE_MODIFY;

    if(start)
    {
        cmd.add_immediate_ba_tid = tid;
        cmd.add_immediate_ba_ssn = ssn;
        cmd.rx_ba_window         = window;
    }
    else
        cmd.remove_immediate_ba_tid = tid;

    cmd.modify_mask = start ? IWX_STA_MODIFY_ADD_BA_TID : IWX_STA_MODIFY_REMOVE_BA_TID;
    set_command(c, IWX_ADD_STA, &cmd, sizeof(cmd));
}

unsigned iwx_rx_ba_ends(const uint8_t baid[IWX_BA_TIDS], bool baid_cmd, int baid_version, iwx_command ends[IWX_BA_TIDS],
                        uint8_t tids[IWX_BA_TIDS])
{
    unsigned n = 0;

    for(uint8_t tid = 0; tid < IWX_BA_TIDS; tid++)
    {
        if(baid[tid] == IWX_NO_BAID) continue;

        iwx_build_rx_ba(&ends[n], baid_cmd, baid_version, false, tid, 0, 0, baid[tid]);
        tids[n++] = tid;
    }

    return n;
}

int iwx_rx_ba_baid(bool baid_cmd, uint32_t status)
{
    uint32_t baid;

    if(baid_cmd)
        baid = status;
    else
    {
        // ADD_STA's status, with the BAID, as iwx_sta_rx_agg_sta_cmd() reads it.
        if((status & IWX_ADD_STA_STATUS_MASK) != IWX_ADD_STA_SUCCESS || !(status & IWX_ADD_STA_BAID_VALID_MASK))
            return -1;

        baid = (status & IWX_ADD_STA_BAID_MASK) >> IWX_ADD_STA_BAID_SHIFT;
    }

    return baid == IWX_RX_REORDER_DATA_INVALID_BAID || baid >= IWX_MAX_BAID ? -1 : (int)baid;
}

bool iwx_parse_bar_release(const void *payload, size_t length, unsigned *sta, unsigned *tid, unsigned *baid,
                           uint16_t *nssn)
{
    struct iwx_bar_frame_release r;

    if(length < sizeof(r)) return false;

    memcpy(&r, payload, sizeof(r));
    *tid  = r.sta_tid & IWX_BAR_FRAME_RELEASE_TID_MASK;
    *sta  = (r.sta_tid & IWX_BAR_FRAME_RELEASE_STA_MASK) >> IWX_BAR_FRAME_RELEASE_STA_SHIFT;
    *baid = (r.ba_info & IWX_BAR_FRAME_RELEASE_BAID_MASK) >> IWX_BAR_FRAME_RELEASE_BAID_SHIFT;
    *nssn = (uint16_t)(r.ba_info & IWX_BAR_FRAME_RELEASE_NSSN_MASK);
    return true;
}

void iwx_build_bar(uint8_t *frame, const uint8_t own[6], const uint8_t bssid[6], unsigned tid, uint16_t ssn)
{
    // Control, subtype 8; the station's address, then the access point's; BAR Control of a compressed bitmap and the
    // TID; the Starting Sequence Control, its fragment number 0.
    memset(frame, 0, IWX_BAR_LENGTH);
    frame[0] = 0x84;
    memcpy(frame + 4, own, 6);
    memcpy(frame + 10, bssid, 6);
    frame[16] = 0x04;
    frame[17] = (uint8_t)((tid & 0x0F) << 4);
    frame[18] = (uint8_t)(ssn << 4);
    frame[19] = (uint8_t)((ssn & 0x0FFF) >> 4);
}

int iwx_monitor_action(const void *payload, size_t length, unsigned mhz, unsigned width, uint32_t *type)
{
    struct iwx_datapath_monitor_notif n;

    if(length < sizeof(n)) return -1;

    memcpy(&n, payload, sizeof(n));
    *type = n.type;

    if(n.type != IWX_DP_MON_NOTIF_TYPE_EXT_CCA || width <= 20) return IWX_MONITOR_IGNORE;

    // 2.4 GHz's 40 MHz, whose secondary channel neighbours of 20 MHz share so often, is left; at 5 and 6 GHz only the
    // station's own frames narrow (D355).
    return mhz >= IWX_MHZ_5GHZ ? IWX_MONITOR_NARROW_TX : IWX_MONITOR_NARROW;
}

bool iwx_tx_stalled(unsigned queued, uint64_t since, uint64_t now)
{ return queued && now >= since && now - since >= IWX_TX_STALL_MS; }

int iwx_agg_tid(const uint8_t *frame, size_t length)
{
    // iwx_tx(): QoS data, not a QoS Null, to a unicast address; its QoS Control after the addresses.
    if(length < 26 || ((frame[0] >> 2) & 3) != 2 || !(frame[0] & 0x80) || (frame[0] & 0x40) || (frame[4] & 1))
        return -1;

    size_t at = (frame[1] & 3) == 3 ? 30 : 24;

    if(length < at + 2) return -1;

    unsigned tid = frame[at] & 0x0F;

    return tid < IWX_AGG_TIDS ? (int)tid : -1;
}

bool iwx_parse_compressed_ba(const void *payload, size_t length, uint8_t sta_id, iwx_ba_notif *n)
{
    struct iwx_compressed_ba_notif ba;

    memset(n, 0, sizeof(*n));

    if(length < sizeof(ba)) return false;

    memcpy(&ba, payload, sizeof(ba));

    // The TFD queues' entries follow, where the structure has its RA-TID entries too, as iwx reads them; the length
    // is checked for both counts, as iwx checks it.
    size_t tfds = sizeof(ba);
    size_t need = tfds + (size_t)ba.ra_tid_cnt * sizeof(struct iwx_compressed_ba_ratid) +
                  (size_t)ba.tfd_cnt * sizeof(struct iwx_compressed_ba_tfd);

    if(ba.sta_id != sta_id || !ba.tfd_cnt || length < need) return false;

    n->flags = ba.flags;
    n->txed  = ba.txed;
    n->done  = ba.done;
    n->rate  = ba.tx_rate;

    for(unsigned i = 0; i < ba.tfd_cnt && n->count < IWX_AGG_TIDS; i++)
    {
        struct iwx_compressed_ba_tfd t;

        memcpy(&t, (const uint8_t *)payload + tfds + i * sizeof(t), sizeof(t));
        n->tfd[n->count++] = (iwx_ba_tfd){t.q_num, t.tfd_index, t.tid};
    }

    return true;
}

bool iwx_tx_resp_ssn(const void *payload, size_t length, unsigned *frames, uint32_t *ssn)
{
    struct iwx_tx_resp r;

    if(length < sizeof(r)) return false;

    memcpy(&r, payload, sizeof(r));

    // After the status of each frame comes the scheduler's SSN.
    size_t at = offsetof(struct iwx_tx_resp, status) + (size_t)(r.frame_count ? r.frame_count : 1) * sizeof(r.status);

    if(length < at + sizeof(*ssn)) return false;

    *frames = r.frame_count;
    memcpy(ssn, (const uint8_t *)payload + at, sizeof(*ssn));
    return true;
}

unsigned iwx_ring_advance(unsigned *tail, unsigned *tail_hw, unsigned to, unsigned queued, unsigned ring_size,
                          unsigned hw_size)
{
    if(to >= hw_size) return 0;

    unsigned n = (to + hw_size - *tail_hw) % hw_size;

    if(n > queued) return 0;

    *tail    = (*tail + n) % ring_size;
    *tail_hw = to;
    return n;
}

size_t iwx_build_notify_width(uint8_t *frame, const uint8_t address[6], const uint8_t bssid[6], bool wide)
{
    // An action frame to the access point, of the HT category, 7: Notify Channel Width, 0, with the width the station
    // receives, 0 for 20 MHz and 1 for any its HT capabilities told (IEEE 802.11-2020 9.6.11.2). Numbered by the
    // device.
    memset(frame, 0, IWX_NOTIFY_WIDTH_LENGTH);
    frame[0] = 0xD0;
    memcpy(frame + 4, bssid, 6);
    memcpy(frame + 10, address, 6);
    memcpy(frame + 16, bssid, 6);
    frame[24] = 7;
    frame[25] = 0;
    frame[26] = wide ? 1 : 0;
    return IWX_NOTIFY_WIDTH_LENGTH;
}

bool iwx_build_phy_context(iwx_command *c, uint32_t action, const iwx_chandef *def, uint8_t valid_rx_ant, bool uhb,
                           bool cdb, int cmd_version, bool rlc_v2, unsigned chains)
{
    if(cmd_version != 3 && cmd_version != 4) return false;

    uint32_t id_and_color = IWX_FW_CMD_ID_AND_COLOR(IWX_PHY_ID, IWX_COLOR);
    uint32_t lmac_id      = is_2ghz(def->mhz) || !cdb ? IWX_LMAC_24G_INDEX : IWX_LMAC_5G_INDEX;
    uint8_t  band         = iwx_mhz_band(def->mhz);
    unsigned channel      = iwx_mhz_number(def->mhz);
    uint8_t  width, ctrl_pos;

    // 6 GHz's channels need the larger channel information of the ultra high band's firmware.
    if(band == IWX_PHY_BAND_6 && !uhb) return false;

    iwx_chandef_info(def, &width, &ctrl_pos);

    // One chain, idle and active, as iwx_auth() adds it, two for MIMO as iwx_run() updates it; the chains are the RLC
    // command's when it is of version 2.
    uint32_t rxchain = rlc_v2 ? 0
                              : (uint32_t)valid_rx_ant << IWX_PHY_RX_CHAIN_VALID_POS |
                                    chains << IWX_PHY_RX_CHAIN_CNT_POS | chains << IWX_PHY_RX_CHAIN_MIMO_CNT_POS;

    // The firmware of the larger channel numbers takes a larger channel's structure in the same command.
    if(uhb)
    {
        struct iwx_phy_context_cmd_uhb cmd;

        memset(&cmd, 0, sizeof(cmd));
        cmd.id_and_color = id_and_color;
        cmd.action       = action;
        cmd.lmac_id      = lmac_id;
        cmd.ci.band      = band;
        cmd.ci.channel   = channel;
        cmd.ci.width     = width;
        cmd.ci.ctrl_pos  = ctrl_pos;
        cmd.rxchain_info = rxchain;
        set_command(c, IWX_PHY_CONTEXT_CMD, &cmd, sizeof(cmd));
    }
    else
    {
        struct iwx_phy_context_cmd cmd;

        memset(&cmd, 0, sizeof(cmd));
        cmd.id_and_color = id_and_color;
        cmd.action       = action;
        cmd.lmac_id      = lmac_id;
        cmd.ci.band      = band;
        cmd.ci.channel   = (uint8_t)channel;
        cmd.ci.width     = width;
        cmd.ci.ctrl_pos  = ctrl_pos;
        cmd.rxchain_info = rxchain;
        set_command(c, IWX_PHY_CONTEXT_CMD, &cmd, sizeof(cmd));
    }

    return true;
}

void iwx_build_rlc(iwx_command *c, uint8_t valid_rx_ant, unsigned chains)
{
    struct iwx_rlc_config_cmd cmd;

    memset(&cmd, 0, sizeof(cmd));
    cmd.phy_id            = IWX_PHY_ID;
    cmd.rlc.rx_chain_info = (uint32_t)valid_rx_ant << IWX_PHY_RX_CHAIN_VALID_POS | chains << IWX_PHY_RX_CHAIN_CNT_POS |
                            chains << IWX_PHY_RX_CHAIN_MIMO_CNT_POS;
    set_command(c, iwx_cmd_id(IWX_RLC_CONFIG_CMD, IWX_DATA_PATH_GROUP, 2), &cmd, sizeof(cmd));
}

void iwx_build_listener_mac(iwx_command *c, uint32_t action, const uint8_t address[6], bool assoc)
{
    struct iwx_mac_ctx_cmd cmd;

    memset(&cmd, 0, sizeof(cmd));
    cmd.id_and_color = IWX_FW_CMD_ID_AND_COLOR(IWX_MAC_ID, IWX_COLOR);
    cmd.action       = action;

    if(action != IWX_FW_CTXT_ACTION_REMOVE)
    {
        cmd.mac_type = IWX_FW_MAC_TYPE_LISTENER;
        cmd.tsf_id   = IWX_TSF_ID_A;
        memcpy(cmd.node_addr, address, 6);
        memset(cmd.bssid_addr, 0xFF, 6);

        // Every frame of every network, beacons and probe requests too. iwx asks for the FCS too, with
        // IWX_MAC_FILTER_IN_CRC32, which the 802.11 layer does not take: it is left out.
        cmd.filter_flags = IWX_MAC_FILTER_ACCEPT_GRP | IWX_MAC_FILTER_IN_PROMISC | IWX_MAC_FILTER_IN_CONTROL_AND_MGMT |
                           IWX_MAC_FILTER_IN_BEACON | IWX_MAC_FILTER_IN_PROBE_REQUEST;

        // iwx_mac_ctxt_cmd_fill_sta() of a node that has joined no network.
        cmd.sta.is_assoc        = assoc;
        cmd.sta.listen_interval = 10;
    }

    set_command(c, IWX_MAC_CONTEXT_CMD, &cmd, sizeof(cmd));
}

void iwx_build_binding(iwx_command *c, uint32_t action, unsigned mhz, bool cdb)
{
    struct iwx_binding_cmd cmd;

    memset(&cmd, 0, sizeof(cmd));
    cmd.id_and_color = IWX_FW_CMD_ID_AND_COLOR(IWX_PHY_ID, IWX_COLOR);
    cmd.action       = action;
    cmd.phy          = IWX_FW_CMD_ID_AND_COLOR(IWX_PHY_ID, IWX_COLOR);
    cmd.macs[0]      = IWX_FW_CMD_ID_AND_COLOR(IWX_MAC_ID, IWX_COLOR);

    for(int i = 1; i < IWX_MAX_MACS_IN_BINDING; i++) cmd.macs[i] = IWX_FW_CTXT_INVALID;

    cmd.lmac_id = is_2ghz(mhz) || !cdb ? IWX_LMAC_24G_INDEX : IWX_LMAC_5G_INDEX;
    set_command(c, IWX_BINDING_CONTEXT_CMD, &cmd, sizeof(cmd));
}

void iwx_build_monitor_station(iwx_command *c)
{
    struct iwx_add_sta_cmd cmd;

    // Of any address: the monitor's station, general purpose.
    memset(&cmd, 0, sizeof(cmd));
    cmd.sta_id            = IWX_MONITOR_STA_ID;
    cmd.station_type      = IWX_STA_GENERAL_PURPOSE;
    cmd.mac_id_n_color    = IWX_FW_CMD_ID_AND_COLOR(IWX_MAC_ID, IWX_COLOR);
    cmd.add_modify        = 0;
    cmd.station_flags_msk = IWX_STA_FLG_FAT_EN_MSK | IWX_STA_FLG_MIMO_EN_MSK;
    set_command(c, IWX_ADD_STA, &cmd, sizeof(cmd));
}

bool iwx_build_queue(iwx_command *c, int cmd_version, uint8_t sta_id, uint8_t tid, unsigned slots, uint64_t descriptors,
                     uint64_t byte_counts)
{
    uint32_t cb_size = (uint32_t)IWX_TFD_QUEUE_CB_SIZE(slots);

    if(cmd_version == 0 || cmd_version == IWX_FW_CMD_VER_UNKNOWN)
    {
        struct iwx_tx_queue_cfg_cmd cmd;

        memset(&cmd, 0, sizeof(cmd));
        cmd.sta_id        = sta_id;
        cmd.tid           = tid;
        cmd.flags         = IWX_TX_QUEUE_CFG_ENABLE_QUEUE;
        cmd.cb_size       = cb_size;
        cmd.byte_cnt_addr = byte_counts;
        cmd.tfdq_addr     = descriptors;
        set_command(c, IWX_SCD_QUEUE_CFG, &cmd, sizeof(cmd));
        return true;
    }

    if(cmd_version != 3) return false;

    struct iwx_scd_queue_cfg_cmd cmd;

    memset(&cmd, 0, sizeof(cmd));
    cmd.operation            = IWX_SCD_QUEUE_ADD;
    cmd.u.add.tfdq_dram_addr = descriptors;
    cmd.u.add.bc_dram_addr   = byte_counts;
    cmd.u.add.cb_size        = cb_size;
    cmd.u.add.sta_mask       = 1u << sta_id;
    cmd.u.add.tid            = tid;
    set_command(c, IWX_WIDE_ID(IWX_DATA_PATH_GROUP, IWX_SCD_QUEUE_CONFIG_CMD), &cmd, sizeof(cmd));
    return true;
}

void iwx_build_sf(iwx_command *c, uint32_t state, bool joined, unsigned streams)
{
    // iwx_sf_full_timeout_def[] without a network, iwx_sf_full_timeout[] in one.
    static const uint32_t timeouts_def[IWX_SF_NUM_SCENARIO][IWX_SF_NUM_TIMEOUT_TYPES] = {
        {IWX_SF_SINGLE_UNICAST_AGING_TIMER_DEF, IWX_SF_SINGLE_UNICAST_IDLE_TIMER_DEF},
        {   IWX_SF_AGG_UNICAST_AGING_TIMER_DEF,    IWX_SF_AGG_UNICAST_IDLE_TIMER_DEF},
        {         IWX_SF_MCAST_AGING_TIMER_DEF,          IWX_SF_MCAST_IDLE_TIMER_DEF},
        {            IWX_SF_BA_AGING_TIMER_DEF,             IWX_SF_BA_IDLE_TIMER_DEF},
        {         IWX_SF_TX_RE_AGING_TIMER_DEF,          IWX_SF_TX_RE_IDLE_TIMER_DEF},
    };
    static const uint32_t timeouts[IWX_SF_NUM_SCENARIO][IWX_SF_NUM_TIMEOUT_TYPES] = {
        {IWX_SF_SINGLE_UNICAST_AGING_TIMER, IWX_SF_SINGLE_UNICAST_IDLE_TIMER},
        {   IWX_SF_AGG_UNICAST_AGING_TIMER,    IWX_SF_AGG_UNICAST_IDLE_TIMER},
        {         IWX_SF_MCAST_AGING_TIMER,          IWX_SF_MCAST_IDLE_TIMER},
        {            IWX_SF_BA_AGING_TIMER,             IWX_SF_BA_IDLE_TIMER},
        {         IWX_SF_TX_RE_AGING_TIMER,          IWX_SF_TX_RE_IDLE_TIMER},
    };
    struct iwx_sf_cfg_cmd cmd;

    // iwx_fill_sf_command(): the scan's watermark; for full on, MIMO2's without a network, in one the node's: a legacy
    // one's, or an HT one's of its streams.
    memset(&cmd, 0, sizeof(cmd));
    cmd.state                           = state;
    cmd.watermark[IWX_SF_LONG_DELAY_ON] = IWX_SF_W_MARK_SCAN;
    cmd.watermark[IWX_SF_FULL_ON]       = !joined || state != IWX_SF_FULL_ON ? IWX_SF_W_MARK_MIMO2
                                          : streams >= 2                     ? IWX_SF_W_MARK_MIMO2
                                          : streams == 1                     ? IWX_SF_W_MARK_SISO
                                                                             : IWX_SF_W_MARK_LEGACY;

    for(int i = 0; i < IWX_SF_NUM_SCENARIO; i++)
        for(int j = 0; j < IWX_SF_NUM_TIMEOUT_TYPES; j++) cmd.long_delay_timeouts[i][j] = IWX_SF_LONG_DELAY_AGING_TIMER;

    if(joined && state == IWX_SF_FULL_ON)
        memcpy(cmd.full_on_timeouts, timeouts, sizeof(timeouts));
    else
        memcpy(cmd.full_on_timeouts, timeouts_def, sizeof(timeouts_def));

    set_command(c, IWX_REPLY_SF_CFG_CMD, &cmd, sizeof(cmd));
}

/// iwx_rates[]'s legacy part: the rate in 500 kbit/s and its PLCP value.
static const struct
{
    uint8_t rate, plcp;
} rates[] = {
    {  2,  IWX_RATE_1M_PLCP},
    {  4,  IWX_RATE_2M_PLCP},
    { 11,  IWX_RATE_5M_PLCP},
    { 22, IWX_RATE_11M_PLCP},
    { 12,  IWX_RATE_6M_PLCP},
    { 18,  IWX_RATE_9M_PLCP},
    { 24, IWX_RATE_12M_PLCP},
    { 36, IWX_RATE_18M_PLCP},
    { 48, IWX_RATE_24M_PLCP},
    { 72, IWX_RATE_36M_PLCP},
    { 96, IWX_RATE_48M_PLCP},
    {108, IWX_RATE_54M_PLCP},
};

#define RIDX_OFDM 4

uint32_t iwx_rate_n_flags(unsigned rate, int version)
{
    int ridx = -1;

    for(int i = 0; i < (int)(sizeof(rates) / sizeof(rates[0])); i++)
        if(rates[i].rate == rate) ridx = i;

    // An unknown rate: the lowest, 1 Mbit/s.
    if(ridx < 0) ridx = 0;

    uint32_t flags = IWX_RATE_MCS_ANT_A_MSK;
    bool     cck   = ridx < RIDX_OFDM;

    if(version >= 2)
    {
        // The index in the 11b rate set, or in the 11a one, iwx_fw_rateidx_cck() and iwx_fw_rateidx_ofdm().
        flags |= cck ? IWX_RATE_MCS_CCK_MSK : IWX_RATE_MCS_LEGACY_OFDM_MSK;
        flags |= (uint32_t)(cck ? ridx : ridx - RIDX_OFDM) & IWX_RATE_LEGACY_RATE_MSK;
    }
    else
    {
        if(cck) flags |= IWX_RATE_MCS_CCK_MSK_V1;

        flags |= rates[ridx].plcp;
    }

    return flags;
}

static bool is_multicast(const uint8_t *address) { return address[0] & 1; }

uint32_t iwx_tx_flags(const uint8_t *frame, size_t length, bool rate_scaling, unsigned rate, unsigned data_rate,
                      int version, uint32_t *rate_n_flags)
{
    unsigned type  = (frame[0] >> 2) & 3;
    uint32_t flags = 0;

    // Management, control and group frames at the rate given, a basic one; data frames to the access point at the
    // firmware's rate scaling, as iwx, or at the layer's rate when the firmware has none.
    if(type != 2 || is_multicast(frame + 4) || !rate_scaling)
    {
        flags |= IWX_TX_FLAGS_CMD_RATE;
        *rate_n_flags = iwx_rate_n_flags(type == 2 && !is_multicast(frame + 4) ? data_rate : rate, version);
    }
    else
        *rate_n_flags = 0;

    // iwx sends at high priority while the keys are agreed: the EAPOL frames, sent in the clear before the keys.
    static const uint8_t eapol[8] = {0xAA, 0xAA, 0x03, 0x00, 0x00, 0x00, 0x88, 0x8E};
    size_t               header   = iwx_header_length(frame);

    if(type == 2 && !(frame[1] & 0x40) && length >= header + sizeof(eapol) &&
       memcmp(frame + header, eapol, sizeof(eapol)) == 0)
        flags |= IWX_TX_FLAGS_HIGH_PRI;

    return flags;
}

bool iwx_has_sec_key(int sec_key_version) { return sec_key_version != 0 && sec_key_version != IWX_FW_CMD_VER_UNKNOWN; }

void iwx_build_key(iwx_command *c, int sec_key_version, uint8_t sta_id, bool group, uint8_t index, const uint8_t *key,
                   bool mfp, bool remove)
{
    mfp = mfp && !group;

    if(iwx_has_sec_key(sec_key_version))
    {
        // iwx_mld_set_sta_key_cmd(): the key of a mask of stations and a key ID; taken out with the same fields.
        struct iwx_sec_key_cmd cmd;

        memset(&cmd, 0, sizeof(cmd));
        cmd.action         = remove ? IWX_FW_CTXT_ACTION_REMOVE : IWX_FW_CTXT_ACTION_ADD;
        cmd.u.add.sta_mask = 1u << sta_id;
        cmd.u.add.key_id   = index;
        cmd.u.add.key_flags =
            IWX_SEC_KEY_FLAG_CIPHER_CCMP | (group ? IWX_SEC_KEY_FLAG_MCAST_KEY : 0) | (mfp ? IWX_SEC_KEY_FLAG_MFP : 0);
        cmd.u.add.tx_seq = 0;

        if(key) memcpy(cmd.u.add.key, key, 16);

        set_command(c, iwx_cmd_id(IWX_SEC_KEY_CMD, IWX_DATA_PATH_GROUP, 0), &cmd, sizeof(cmd));
        memset(&cmd, 0, sizeof(cmd));
        return;
    }

    // iwx_add_sta_key_cmd(), and iwx_delete_key()'s command: the pairwise key at offset 0, a group key at offset 1.
    struct iwx_add_sta_key_cmd cmd;

    memset(&cmd, 0, sizeof(cmd));
    cmd.common.key_flags =
        (uint16_t)(IWX_STA_KEY_FLG_WEP_KEY_MAP | (index << IWX_STA_KEY_FLG_KEYID_POS & IWX_STA_KEY_FLG_KEYID_MSK));

    if(remove)
        cmd.common.key_flags |= IWX_STA_KEY_NOT_VALID | IWX_STA_KEY_FLG_NO_ENC;
    else
        cmd.common.key_flags |= IWX_STA_KEY_FLG_CCM | (group ? IWX_STA_KEY_MULTICAST : 0) | (mfp ? IWX_STA_KEY_MFP : 0);

    cmd.common.key_offset = group ? 1 : 0;
    cmd.common.sta_id     = sta_id;
    cmd.transmit_seq_cnt  = 0;

    if(key) memcpy(cmd.common.key, key, 16);

    set_command(c, IWX_ADD_STA_KEY, &cmd, sizeof(cmd));
    memset(&cmd, 0, sizeof(cmd));
}

bool iwx_assoc_mfp(const uint8_t *frame, size_t length)
{
    // Capability Information and Listen Interval, and a reassociation's current access point, then the elements.
    if(length < 24 || ((frame[0] >> 2) & 3) != 0 || ((frame[0] >> 4) != 0 && (frame[0] >> 4) != 2)) return false;

    size_t at = 24 + 4 + ((frame[0] >> 4) == 2 ? 6 : 0);

    while(at + 2 <= length && at + 2 + frame[at + 1] <= length)
    {
        const uint8_t *e = frame + at + 2;
        size_t         n = frame[at + 1];

        if(frame[at] == 48)
        {
            // Version, group cipher, pairwise ciphers, AKMs, then the RSN capabilities, MFPC in bit 7.
            size_t p = 2 + 4;

            if(p + 2 > n) return false;

            p += 2 + 4 * (size_t)(e[p] | e[p + 1] << 8);

            if(p + 2 > n) return false;

            p += 2 + 4 * (size_t)(e[p] | e[p + 1] << 8);

            return p + 2 <= n && (e[p] & 0x80);
        }

        at += 2 + n;
    }

    return false;
}

size_t iwx_tx_crypto(const uint8_t *frame, size_t length, const iwx_keys *keys)
{
    // A protected data frame to the access point, of the pairwise key the firmware has.
    if(!keys->pairwise || length < 24 || ((frame[0] >> 2) & 3) != 2 || !(frame[1] & 0x40) || is_multicast(frame + 4))
        return 0;

    size_t header = iwx_header_length(frame);

    // With the layer's CCMP header, of that key: its Extended IV and its key ID.
    if(length < header + IWX_CCMP_HEADER || !(frame[header + 3] & 0x20) ||
       frame[header + 3] >> 6 != keys->pairwise_index)
        return 0;

    return IWX_CCMP_HEADER;
}

size_t iwx_build_tx(uint8_t *command, bool gen3, const uint8_t *frame, size_t header, size_t length,
                    uint32_t rate_n_flags, uint32_t flags, bool encrypt)
{
    // Unencrypted by the firmware, as iwx sends what net80211 encrypted, but for the data frames of a key it has; the
    // MAC header's size in words, padded to 4 bytes in the command.
    uint32_t offload_assist = IWX_TX_CMD_OFFLD_MH_SIZE((header / 2) & IWX_TX_CMD_OFFLD_MH_MASK);

    if(!encrypt) flags |= IWX_TX_FLAGS_ENCRYPT_DIS;

    if(header & 3) offload_assist |= IWX_TX_CMD_OFFLD_PAD;

    if(gen3)
    {
        struct iwx_tx_cmd_gen3 tx;

        memset(&tx, 0, sizeof(tx));
        tx.len            = (uint16_t)length;
        tx.offload_assist = offload_assist;
        tx.flags          = (uint16_t)flags;
        tx.rate_n_flags   = rate_n_flags;
        memcpy(command, &tx, sizeof(tx));
        memcpy(command + sizeof(tx), frame, header);
        memset(command + sizeof(tx) + header, 0, header & 3 ? 4 - (header & 3) : 0);
        return sizeof(tx);
    }

    struct iwx_tx_cmd_gen2 tx;

    memset(&tx, 0, sizeof(tx));
    tx.len            = (uint16_t)length;
    tx.offload_assist = (uint16_t)offload_assist;
    tx.flags          = flags;
    tx.rate_n_flags   = rate_n_flags;
    memcpy(command, &tx, sizeof(tx));
    memcpy(command + sizeof(tx), frame, header);
    memset(command + sizeof(tx) + header, 0, header & 3 ? 4 - (header & 3) : 0);
    return sizeof(tx);
}

/// Station mode.

void iwx_ack_rates(const iwx_bss *bss, unsigned mhz, uint32_t *cck, uint32_t *ofdm)
{
    // The firmware's bitmaps count the 11b rates, then the 11a ones, in order: the rates[] table's indices.
    int lowest_cck = -1, lowest_ofdm = -1;

    *cck  = 0;
    *ofdm = 0;

    for(int i = 0; i < (int)(sizeof(rates) / sizeof(rates[0])); i++)
    {
        bool basic = false;

        for(unsigned n = 0; n < bss->rate_count; n++)
            if((bss->rates[n] & 0x7F) == rates[i].rate && (bss->rates[n] & 0x80)) basic = true;

        if(!basic) continue;

        if(i < RIDX_OFDM)
        {
            if(!is_2ghz(mhz)) continue;

            *cck |= 1u << i;

            if(lowest_cck < 0) lowest_cck = i;
        }
        else
        {
            *ofdm |= 1u << (i - RIDX_OFDM);

            if(lowest_ofdm < 0) lowest_ofdm = i;
        }
    }

    // The mandatory rates below the lowest basic one answer too: 24, 12 and always 6 Mbit/s; 11, 5.5, 2 and always 1.
    if(lowest_ofdm > 8) *ofdm |= 1u << (8 - RIDX_OFDM);

    if(lowest_ofdm > 6) *ofdm |= 1u << (6 - RIDX_OFDM);

    *ofdm |= 1u;

    for(int i = 1; i <= 3; i++)
        if(lowest_cck > i) *cck |= 1u << i;

    *cck |= 1u;
}

/// The default EDCA parameters of a station (IEEE 802.11-2020, Table 9-155), as net80211 sets them without WMM.
typedef struct
{
    uint8_t  ecwmin, ecwmax, aifsn;
    uint16_t txop;  ///< In units of 32 microseconds.
} edca;

static const edca edca_ofdm[4] = {
    {4, 10, 3,  0}, // Best effort.
    {4, 10, 7,  0}, // Background.
    {3,  4, 2, 94}, // Video.
    {2,  3, 2, 47}, // Voice.
};

static const edca edca_cck[4] = {
    {5, 10, 3,   0},
    {5, 10, 7,   0},
    {4,  5, 2, 188},
    {3,  4, 2, 102},
};

/// iwx_ac_to_tx_fifo[]: the FIFO of each access category, best effort, background, video and voice.
static const uint8_t ac_to_tx_fifo[4] = {IWX_GEN2_EDCA_TX_FIFO_BE, IWX_GEN2_EDCA_TX_FIFO_BK, IWX_GEN2_EDCA_TX_FIFO_VI,
                                         IWX_GEN2_EDCA_TX_FIFO_VO};

/** Whether the access point has an OFDM rate: else, at 2.4 GHz, it is an 802.11b network. */
static bool has_ofdm(const iwx_bss *bss)
{
    for(unsigned n = 0; n < bss->rate_count; n++)
    {
        uint8_t r = bss->rates[n] & 0x7F;

        if(r >= 12 && r != 22) return true;
    }

    return false;
}

void iwx_build_station_mac(iwx_command *c, uint32_t action, const uint8_t address[6], const iwx_bss *bss, unsigned mhz,
                           bool assoc)
{
    struct iwx_mac_ctx_cmd cmd;

    // iwx_mac_ctxt_cmd_common() of a station.
    memset(&cmd, 0, sizeof(cmd));
    cmd.id_and_color = IWX_FW_CMD_ID_AND_COLOR(IWX_MAC_ID, IWX_COLOR);
    cmd.action       = action;

    if(action != IWX_FW_CTXT_ACTION_REMOVE)
    {
        cmd.mac_type = IWX_FW_MAC_TYPE_BSS_STA;
        cmd.tsf_id   = IWX_TSF_ID_A;
        memcpy(cmd.node_addr, address, 6);
        memcpy(cmd.bssid_addr, bss->bssid, 6);
        uint32_t cck, ofdm;

        iwx_ack_rates(bss, mhz, &cck, &ofdm);
        cmd.cck_rates  = cck;
        cmd.ofdm_rates = ofdm;

        // Short preamble and short slot as the access point's capabilities tell; at 5 GHz the slot is short.
        cmd.cck_short_preamble = bss->capabilities & 0x0020 ? IWX_MAC_FLG_SHORT_PREAMBLE : 0;
        cmd.short_slot         = !is_2ghz(mhz) || (bss->capabilities & 0x0400) ? IWX_MAC_FLG_SHORT_SLOT : 0;

        const edca *table = is_2ghz(mhz) && !has_ofdm(bss) ? edca_cck : edca_ofdm;

        // The network's EDCA parameters with QoS, WMM's; the defaults without.
        for(int i = 0; i < 4; i++)
        {
            int  txf = ac_to_tx_fifo[i];
            edca e = bss->qos ? (edca){bss->edca[i].ecwmin, bss->edca[i].ecwmax, bss->edca[i].aifsn, bss->edca[i].txop}
                              : table[i];

            cmd.ac[txf].cw_min     = (uint16_t)((1u << e.ecwmin) - 1);
            cmd.ac[txf].cw_max     = (uint16_t)((1u << e.ecwmax) - 1);
            cmd.ac[txf].aifsn      = e.aifsn;
            cmd.ac[txf].fifos_mask = (uint8_t)(1u << txf);
            cmd.ac[txf].edca_txop  = (uint16_t)(e.txop * 32);
        }

        if(bss->qos) cmd.qos_flags |= IWX_MAC_QOS_FLG_UPDATE_EDCA;

        // HT protection, as the network's HT operation asks for it: non-member or mixed protection, 1 and 3; 20 MHz
        // protection, 2, of a 40 MHz channel, the station's.
        if(bss->ht)
        {
            if(bss->ht_protection == 1 || bss->ht_protection == 3)
                cmd.protection_flags |= IWX_MAC_PROT_FLG_HT_PROT | IWX_MAC_PROT_FLG_FAT_PROT;
            else if(bss->ht_protection == 2 && bss->width >= 40)
                cmd.protection_flags |= IWX_MAC_PROT_FLG_HT_PROT | IWX_MAC_PROT_FLG_FAT_PROT;
        }

        // TGN, "HT is enabled": an HE station is a high-throughput one, at 6 GHz too, where HT's elements are not.
        if(bss->ht || bss->he) cmd.qos_flags |= IWX_MAC_QOS_FLG_TGN;

        if(bss->protection) cmd.protection_flags |= IWX_MAC_PROT_FLG_TGG_PROTECT;

        // Group frames, and the beacons: iwx passes them up until it knows the DTIM; the 802.11 layer counts the
        // access point's beacons to tell whether it is still there, so they always are.
        cmd.filter_flags = IWX_MAC_FILTER_ACCEPT_GRP | IWX_MAC_FILTER_IN_BEACON;

        // iwx_mac_ctxt_cmd_fill_sta().
        uint32_t dtim_off = (uint32_t)bss->dtim_count * bss->interval * 1024;

        cmd.sta.is_assoc = assoc;

        if(assoc)
        {
            cmd.sta.dtim_time                = bss->rx_time + dtim_off;
            cmd.sta.dtim_tsf                 = bss->tsf + dtim_off;
            cmd.sta.assoc_beacon_arrive_time = bss->rx_time;
        }

        cmd.sta.bi              = bss->interval;
        cmd.sta.dtim_interval   = (uint32_t)bss->interval * bss->dtim_period;
        cmd.sta.data_policy     = 0;
        cmd.sta.listen_interval = 10;
        cmd.sta.assoc_id        = bss->aid;
    }

    set_command(c, IWX_MAC_CONTEXT_CMD, &cmd, sizeof(cmd));
}

void iwx_build_ap_station(iwx_command *c, const uint8_t bssid[6], bool update, const iwx_bss *bss,
                          const iwx_ht_caps *caps)
{
    struct iwx_add_sta_cmd cmd;

    // A link station of the address of the access point.
    memset(&cmd, 0, sizeof(cmd));
    cmd.sta_id         = IWX_STATION_ID;
    cmd.station_type   = IWX_STA_LINK;
    cmd.mac_id_n_color = IWX_FW_CMD_ID_AND_COLOR(IWX_MAC_ID, IWX_COLOR);

    if(!update) memcpy(cmd.addr, bssid, 6);

    cmd.add_modify        = update ? 1 : 0;
    cmd.station_flags_msk = IWX_STA_FLG_FAT_EN_MSK | IWX_STA_FLG_MIMO_EN_MSK;

    // The channel's width it may be sent at, FAT_EN, as iwx_add_sta_cmd() sets it of the node's channel.
    if(bss && (bss->ht || bss->he))
        cmd.station_flags |= bss->width >= 160  ? IWX_STA_FLG_FAT_EN_160MHZ
                             : bss->width >= 80 ? IWX_STA_FLG_FAT_EN_80MHZ
                             : bss->width >= 40 ? IWX_STA_FLG_FAT_EN_40MHZ
                                                : IWX_STA_FLG_FAT_EN_20MHZ;

    // An HE node at 6 GHz, without HT: MIMO2 when the access point receives two streams and the device has them.
    if(bss && bss->he && !bss->ht && caps && caps->mimo && (bss->he_mcs[0] >> 2 & 3) != 3)
        cmd.station_flags |= IWX_STA_FLG_MIMO_EN_MIMO2;

    // An HT node: MIMO2 when the access point receives MCS 8 to 15 and the device has two streams; the largest A-MPDU
    // it takes, up to 1 MiB, and the spacing of its MPDUs.
    if(bss && bss->ht && caps && caps->ht)
    {
        uint32_t aggsize = bss->ampdu & 0x03;

        cmd.station_flags_msk |= IWX_STA_FLG_MAX_AGG_SIZE_MSK | IWX_STA_FLG_AGG_MPDU_DENS_MSK;

        if(caps->mimo && (bss->rx_mcs[1] || (bss->he && (bss->he_mcs[0] >> 2 & 3) != 3) ||
                          (bss->vht && (bss->vht_rx_mcs >> 2 & 3) != 3)))
            cmd.station_flags |= IWX_STA_FLG_MIMO_EN_MIMO2;

        // A VHT node's largest A-MPDU is its VHT capabilities', as iwx takes it.
        if(bss->vht) aggsize = bss->vht_caps >> 23 & 7;

        if(aggsize > IWX_STA_FLG_MAX_AGG_SIZE_1024K >> IWX_STA_FLG_MAX_AGG_SIZE_SHIFT)
            aggsize = IWX_STA_FLG_MAX_AGG_SIZE_1024K >> IWX_STA_FLG_MAX_AGG_SIZE_SHIFT;

        cmd.station_flags |= aggsize << IWX_STA_FLG_MAX_AGG_SIZE_SHIFT & IWX_STA_FLG_MAX_AGG_SIZE_MSK;

        switch(bss->ampdu >> 2 & 0x07)
        {
            case 4:
                cmd.station_flags |= IWX_STA_FLG_AGG_MPDU_DENS_2US;
                break;
            case 5:
                cmd.station_flags |= IWX_STA_FLG_AGG_MPDU_DENS_4US;
                break;
            case 6:
                cmd.station_flags |= IWX_STA_FLG_AGG_MPDU_DENS_8US;
                break;
            case 7:
                cmd.station_flags |= IWX_STA_FLG_AGG_MPDU_DENS_16US;
                break;
            default:
                break;
        }
    }

    set_command(c, IWX_ADD_STA, &cmd, sizeof(cmd));
}

void iwx_build_remove_station(iwx_command *c, uint8_t sta_id)
{
    struct iwx_rm_sta_cmd cmd;

    memset(&cmd, 0, sizeof(cmd));
    cmd.sta_id = sta_id;
    set_command(c, IWX_REMOVE_STA, &cmd, sizeof(cmd));
}

void iwx_build_drain(iwx_command *c, uint8_t sta_id, bool drain)
{
    struct iwx_add_sta_cmd cmd;

    memset(&cmd, 0, sizeof(cmd));
    cmd.mac_id_n_color    = IWX_FW_CMD_ID_AND_COLOR(IWX_MAC_ID, IWX_COLOR);
    cmd.sta_id            = sta_id;
    cmd.add_modify        = IWX_STA_MODE_MODIFY;
    cmd.station_flags     = drain ? IWX_STA_FLG_DRAIN_FLOW : 0;
    cmd.station_flags_msk = IWX_STA_FLG_DRAIN_FLOW;
    set_command(c, IWX_ADD_STA, &cmd, sizeof(cmd));
}

void iwx_build_flush(iwx_command *c, uint8_t sta_id, uint16_t tids)
{
    struct iwx_tx_path_flush_cmd cmd;

    memset(&cmd, 0, sizeof(cmd));
    cmd.sta_id   = sta_id;
    cmd.tid_mask = tids;
    set_command(c, IWX_TXPATH_FLUSH, &cmd, sizeof(cmd));
}

bool iwx_build_queue_remove(iwx_command *c, int cmd_version, uint8_t sta_id, uint8_t tid)
{
    if(cmd_version == 0 || cmd_version == IWX_FW_CMD_VER_UNKNOWN)
    {
        struct iwx_tx_queue_cfg_cmd cmd;

        // The "queue enabled" flag cleared.
        memset(&cmd, 0, sizeof(cmd));
        cmd.sta_id = sta_id;
        cmd.tid    = tid;
        set_command(c, IWX_SCD_QUEUE_CFG, &cmd, sizeof(cmd));
        return true;
    }

    if(cmd_version != 3) return false;

    struct iwx_scd_queue_cfg_cmd cmd;

    memset(&cmd, 0, sizeof(cmd));
    cmd.operation         = IWX_SCD_QUEUE_REMOVE;
    cmd.u.remove.sta_mask = 1u << sta_id;
    cmd.u.remove.tid      = tid;
    set_command(c, IWX_WIDE_ID(IWX_DATA_PATH_GROUP, IWX_SCD_QUEUE_CONFIG_CMD), &cmd, sizeof(cmd));
    return true;
}

void iwx_build_session_protection(iwx_command *c, uint32_t action, uint32_t duration_tu)
{
    struct iwx_session_prot_cmd cmd;

    memset(&cmd, 0, sizeof(cmd));
    cmd.id_and_color = IWX_FW_CMD_ID_AND_COLOR(IWX_MAC_ID, IWX_COLOR);
    cmd.action       = action;
    cmd.conf_id      = IWX_SESSION_PROTECT_CONF_ASSOC;
    cmd.duration_tu  = action == IWX_FW_CTXT_ACTION_REMOVE ? 0 : duration_tu;
    set_command(c, iwx_cmd_id(IWX_SESSION_PROTECTION_CMD, IWX_MAC_CONF_GROUP, 0), &cmd, sizeof(cmd));
}

uint16_t iwx_he_mcs_bitmap(uint16_t a, uint16_t b, unsigned nss)
{
    unsigned x = a >> 2 * (nss - 1) & 3, y = b >> 2 * (nss - 1) & 3;

    // 0: MCS 0 to 7, 1: 0 to 9, 2: 0 to 11, 3: none; the lesser of both.
    if(nss < 1 || nss > 8 || x == 3 || y == 3) return 0;

    unsigned m = x < y ? x : y;

    return m == 0 ? 0x00FF : m == 1 ? 0x03FF : 0x0FFF;
}

/** TLC_MNG_CONFIG's width, IWX_TLC_MNG_CH_WIDTH_*, of a channel of @p width MHz. */
static uint8_t tlc_width(unsigned width)
{
    return width >= 160  ? IWX_TLC_MNG_CH_WIDTH_160MHZ
           : width >= 80 ? IWX_TLC_MNG_CH_WIDTH_80MHZ
           : width >= 40 ? IWX_TLC_MNG_CH_WIDTH_40MHZ
                         : IWX_TLC_MNG_CH_WIDTH_20MHZ;
}

/** iwx_rs_vht_rates(): the VHT-MCS bitmap of @p nss streams an access point's map gives; MCS 9 not on 20 MHz. */
static uint16_t vht_rates(uint16_t map, unsigned nss, unsigned width)
{
    switch(map >> 2 * (nss - 1) & 3)
    {
        case 0:
            return 0x00FF;
        case 1:
            return 0x01FF;
        case 2:
            return width > 20 ? 0x03FF : 0x01FF;
        default:
            return 0;
    }
}

bool iwx_build_tlc(iwx_command *c, int cmd_version, const iwx_bss *bss, const iwx_ht_caps *caps,
                   const iwx_vht_caps *vht, const iwx_he_caps *he)
{
    // iwx_rs_rval2idx(): the index in the 11g rate set, which is the rates[] table's.
    uint16_t non_ht = 0;

    for(unsigned n = 0; n < bss->rate_count; n++)
        for(int i = 0; i < (int)(sizeof(rates) / sizeof(rates[0])); i++)
            if(rates[i].rate == (bss->rates[n] & 0x7F)) non_ht |= (uint16_t)(1u << i);

    if(!non_ht) return false;

    uint16_t mcs[IWX_TLC_NSS_MAX][IWX_TLC_MCS_PER_BW_NUM_V4];
    uint16_t flags = 0, mpdu;
    uint8_t  sgi   = 0, mode, chains;
    unsigned width = bss->width ? bss->width : 20;

    memset(mcs, 0, sizeof(mcs));

    if(bss->he && he && he->he)
    {
        // An HE node: the HE-MCS the device sends and the access point receives, of each number of streams, up to 80
        // MHz and at 160 MHz, in the places of iwx_rs_vht_rates()' MCS; LDPC when both take it, STBC when the access
        // point receives it and the device sends it.
        mode = IWX_TLC_MNG_MODE_HE;

        for(unsigned nss = 1; nss <= (he->mimo ? 2u : 1u); nss++)
        {
            mcs[nss - 1][IWX_TLC_MCS_PER_BW_80] = iwx_he_mcs_bitmap(bss->he_mcs[0], he->mcs[1], nss);

            if(width >= 160) mcs[nss - 1][IWX_TLC_MCS_PER_BW_160] = iwx_he_mcs_bitmap(bss->he_mcs[2], he->mcs[3], nss);
        }

        if((bss->he_phy[1] & 0x20) && (he->phy[1] & 0x20)) flags |= IWX_TLC_MNG_CFG_FLAGS_LDPC_MSK;

        if((bss->he_phy[2] & 0x08) && (he->phy[2] & 0x04)) flags |= IWX_TLC_MNG_CFG_FLAGS_STBC_MSK;

        chains = mcs[IWX_TLC_NSS_2][IWX_TLC_MCS_PER_BW_80] ? IWX_TLC_MNG_CHAIN_A_MSK | IWX_TLC_MNG_CHAIN_B_MSK
                                                           : IWX_TLC_MNG_CHAIN_A_MSK;
        mpdu   = IWX_HE_MAX_LEN;
    }
    else if(bss->vht && vht && vht->vht && caps && caps->ht)
    {
        // A VHT node, iwx_rs_init_v4(): the VHT-MCS of each number of streams up to 80 MHz, short GI at 20 and 40 MHz
        // as the HT capabilities tell and at 80 MHz as the VHT ones do, STBC when it receives it.
        mode                                      = IWX_TLC_MNG_MODE_VHT;
        mcs[IWX_TLC_NSS_1][IWX_TLC_MCS_PER_BW_80] = vht_rates(bss->vht_rx_mcs, 1, width);
        mcs[IWX_TLC_NSS_2][IWX_TLC_MCS_PER_BW_80] = caps->mimo ? vht_rates(bss->vht_rx_mcs, 2, width) : 0;

        if(bss->ht_caps & caps->capabilities & 0x0020) sgi |= 1u << IWX_TLC_MNG_CH_WIDTH_20MHZ;

        if(width >= 40 && (bss->ht_caps & caps->capabilities & 0x0040)) sgi |= 1u << IWX_TLC_MNG_CH_WIDTH_40MHZ;

        if(width >= 80 && (bss->vht_caps & vht->capabilities & 0x20)) sgi |= 1u << IWX_TLC_MNG_CH_WIDTH_80MHZ;

        if(caps->tx_stbc && (bss->vht_caps & 0x0700)) flags |= IWX_TLC_MNG_CFG_FLAGS_STBC_MSK;

        chains = mcs[IWX_TLC_NSS_2][IWX_TLC_MCS_PER_BW_80] ? IWX_TLC_MNG_CHAIN_A_MSK | IWX_TLC_MNG_CHAIN_B_MSK
                                                           : IWX_TLC_MNG_CHAIN_A_MSK;
        mpdu   = IWX_HE_MAX_LEN;

        if(width > 80) width = 80;
    }
    else if(bss->ht && caps && caps->ht)
    {
        // An HT node, iwx_rs_ht_rates(): the MCS both have, of one stream, and of two with MIMO, each from bit 0; short
        // GI at 20 and 40 MHz when both have it; STBC when the device sends it and the access point receives it.
        mode                                      = IWX_TLC_MNG_MODE_HT;
        mcs[IWX_TLC_NSS_1][IWX_TLC_MCS_PER_BW_80] = (uint16_t)(bss->rx_mcs[0] & caps->mcs[0]);
        mcs[IWX_TLC_NSS_2][IWX_TLC_MCS_PER_BW_80] = caps->mimo ? (uint16_t)(bss->rx_mcs[1] & caps->mcs[1]) : 0;

        if(bss->ht_caps & caps->capabilities & 0x0020) sgi |= 1u << IWX_TLC_MNG_CH_WIDTH_20MHZ;

        if(width >= 40 && (bss->ht_caps & caps->capabilities & 0x0040)) sgi |= 1u << IWX_TLC_MNG_CH_WIDTH_40MHZ;

        if(caps->tx_stbc && (bss->ht_caps & 0x0300)) flags |= IWX_TLC_MNG_CFG_FLAGS_STBC_MSK;

        chains = caps->mimo ? IWX_TLC_MNG_CHAIN_A_MSK | IWX_TLC_MNG_CHAIN_B_MSK : IWX_TLC_MNG_CHAIN_A_MSK;
        mpdu   = IWX_HT_MAX_LEN;

        if(width > 40) width = 40;
    }
    else
    {
        mode   = IWX_TLC_MNG_MODE_NON_HT;
        chains = IWX_TLC_MNG_CHAIN_A_MSK;
        mpdu   = IWX_MAX_LEN;
        width  = 20;
    }

    uint32_t id = iwx_cmd_id(IWX_TLC_MNG_CONFIG_CMD, IWX_DATA_PATH_GROUP, 0);

    if(cmd_version == 4)
    {
        struct iwx_tlc_config_cmd_v4 cmd;

        memset(&cmd, 0, sizeof(cmd));
        cmd.sta_id            = IWX_STATION_ID;
        cmd.max_ch_width      = tlc_width(width);
        cmd.mode              = mode;
        cmd.chains            = chains;
        cmd.sgi_ch_width_supp = sgi;
        cmd.flags             = flags;
        cmd.non_ht_rates      = non_ht;
        memcpy(cmd.ht_rates, mcs, sizeof(cmd.ht_rates));
        cmd.max_mpdu_len = mpdu;
        set_command(c, id, &cmd, sizeof(cmd));
        return true;
    }

    // iwx_rs_init() takes any other version for the third.
    struct iwx_tlc_config_cmd_v3 cmd;

    memset(&cmd, 0, sizeof(cmd));
    cmd.sta_id       = IWX_STATION_ID;
    cmd.max_ch_width = tlc_width(width);
    cmd.mode         = mode;
    cmd.chains       = chains;
    cmd.flags        = flags;
    cmd.non_ht_rates = non_ht;

    for(int n = 0; n < IWX_TLC_NSS_MAX; n++)
        for(int w = 0; w < IWX_TLC_MCS_PER_BW_NUM_V3; w++) cmd.ht_rates[n][w] = mcs[n][w];

    cmd.max_mpdu_len      = mpdu;
    cmd.sgi_ch_width_supp = sgi;
    set_command(c, id, &cmd, sizeof(cmd));
    return true;
}

bool iwx_build_he_sta(iwx_command *c, int cmd_version, const iwx_bss *bss)
{
    if(!bss->he || (cmd_version != 1 && cmd_version != 2 && cmd_version != IWX_FW_CMD_VER_UNKNOWN)) return false;

    struct iwx_he_sta_context_cmd_v2  cmd;
    struct iwx_he_sta_context_cmd_v1 *v1 = &cmd.v1;

    memset(&cmd, 0, sizeof(cmd));
    v1->sta_id    = IWX_STATION_ID;
    v1->tid_limit = 1;

    // The HE Operation's BSS Color Information: the color, B0-B5, and BSS Color Disabled, B7.
    v1->bss_color = bss->he_color & 0x3F;

    if(bss->he_color & 0x80) v1->flags |= IWX_STA_CTXT_HE_BSS_COLOR_DIS;

    // Its parameters: Default PE Duration, B0-B2, in 4 us; TXOP Duration RTS Threshold, B4-B13, in 32 us.
    v1->htc_trig_based_pkt_ext = (uint8_t)(bss->he_params & 7);
    v1->frame_time_rts_th      = (uint16_t)(bss->he_params >> 4 & 0x3FF);

    // The packet extension the access point needs: its nominal packet padding (PHY B78-B79), 0, 8 or 16 us, for every
    // number of streams and width; 16 us when it gives PPE thresholds (B55), which are not kept.
    unsigned padding = bss->he_phy[6] & 0x80 ? 2 : bss->he_phy[9] >> 6 & 3;
    uint8_t  low     = padding ? IWX_HE_PKT_EXT_BPSK : IWX_HE_PKT_EXT_NONE;
    uint8_t  high    = padding >= 2 ? IWX_HE_PKT_EXT_BPSK : IWX_HE_PKT_EXT_NONE;

    for(int n = 0; n < IWX_HE_MAX_SUPP_NSS; n++)
        for(int w = 0; w < IWX_HE_MAX_CHANNEL_BW_INDX_1; w++)
        {
            v1->pkt_ext.pkt_ext_qam_th[n][w][0] = low;
            v1->pkt_ext.pkt_ext_qam_th[n][w][1] = high;
        }

    if(padding) v1->flags |= IWX_STA_CTXT_HE_PACKET_EXT;

    // The station's HE MAC capabilities have no Ack-Enabled Aggregation Support (B22): the firmware is told it does
    // not take A-MPDUs that mix frames to be acknowledged with others, as iwlwifi's driver tells it (D342).
    v1->flags |= IWX_STA_CTXT_HE_NIC_NOT_ACK_ENABLED;

    // The trigger-based queues' parameters, by the firmware's AC_BK, AC_BE, AC_VI and AC_VO: the network's EDCA ones,
    // its MU EDCA Parameter Set not being read; IWX_STA_CTXT_HE_MU_EDCA_CW stays clear.
    static const int from_ac[4] = {1, 0, 2, 3};  // The layer's order is best effort, background, video, voice.

    for(int i = 0; i < 4; i++)
    {
        const iwx_edca *e = &bss->edca[from_ac[i]];

        v1->trig_based_txf[i].cwmin   = (uint16_t)((1u << e->ecwmin) - 1);
        v1->trig_based_txf[i].cwmax   = (uint16_t)((1u << e->ecwmax) - 1);
        v1->trig_based_txf[i].aifsn   = e->aifsn;
        v1->trig_based_txf[i].mu_time = 0;
    }

    set_command(c, iwx_cmd_id(IWX_STA_HE_CTXT_CMD, IWX_DATA_PATH_GROUP, 0), &cmd,
                cmd_version == 2 ? sizeof(cmd) : sizeof(*v1));
    return true;
}

void iwx_build_mcc(iwx_command *c, const char alpha2[2], uint8_t source)
{
    struct iwx_mcc_update_cmd cmd;

    // The two letters, the first in the high byte, as iwx_send_update_mcc_cmd() writes "ZZ".
    memset(&cmd, 0, sizeof(cmd));
    cmd.mcc       = (uint16_t)((uint8_t)alpha2[0] << 8 | (uint8_t)alpha2[1]);
    cmd.source_id = source;
    set_command(c, IWX_MCC_UPDATE_CMD, &cmd, sizeof(cmd));
}

void iwx_build_mcast_filter(iwx_command *c, const uint8_t bssid[6])
{
    struct iwx_mcast_filter_cmd cmd;

    // Rounded up to 4 bytes, as iwx sends it: the structure is 12.
    memset(&cmd, 0, sizeof(cmd));
    cmd.filter_own = 1;
    cmd.port_id    = 0;
    cmd.count      = 0;
    cmd.pass_all   = 1;
    memcpy(cmd.bssid, bssid, 6);
    set_command(c, IWX_MCAST_FILTER_CMD, &cmd, sizeof(cmd));
}

void iwx_build_power(iwx_command *device, iwx_command *mac, const iwx_bss *bss)
{
    struct iwx_device_power_cmd dcmd;
    struct iwx_mac_power_cmd    mcmd;

    // Level 0: no power saving, of the device or of the station.
    memset(&dcmd, 0, sizeof(dcmd));
    set_command(device, IWX_POWER_TABLE_CMD, &dcmd, sizeof(dcmd));

    // The keep-alive period, at least three DTIM intervals and 25 seconds, in seconds.
    uint32_t dtim_msec  = (uint32_t)(bss->dtim_period ? bss->dtim_period : 1) * bss->interval;
    uint32_t keep_alive = 3 * dtim_msec > 25000 ? 3 * dtim_msec : 25000;

    memset(&mcmd, 0, sizeof(mcmd));
    mcmd.id_and_color       = IWX_FW_CMD_ID_AND_COLOR(IWX_MAC_ID, IWX_COLOR);
    mcmd.keep_alive_seconds = (uint16_t)((keep_alive + 999) / 1000);
    set_command(mac, IWX_MAC_PM_POWER_TABLE, &mcmd, sizeof(mcmd));
}

/// The firmware's own scan (D345).

#define SCAN_DWELL_ACTIVE      10   ///< iwx's IWX_SCAN_DWELL_ACTIVE, in TUs,
#define SCAN_DWELL_PASSIVE     110  ///< and IWX_SCAN_DWELL_PASSIVE.
#define SCAN_ADWELL_BUDGET     300  ///< IWX_SCAN_ADWELL_MAX_BUDGET_FULL_SCAN: TUs adaptive dwell may add,
#define SCAN_ADWELL_DIRECTED   100  ///< and IWX_SCAN_ADWELL_MAX_BUDGET_DIRECTED_SCAN, for a network named.
#define SCAN_ADWELL_HB_APS     8    ///< The access points adaptive dwell waits for on a 5 GHz channel,
#define SCAN_ADWELL_LB_APS     2    ///< on a 2.4 GHz one,
#define SCAN_ADWELL_SOCIAL_APS 10   ///< and on channels 1, 6 and 11.
#define SCAN_N_APS_GO_FRIENDLY 10   ///< iwx's n_aps_override.
#define SCAN_N_APS_SOCIAL_CHS  2
#define SCAN_6GHZ_BSSIDS_PSC   6  ///< iwlwifi's most BSSIDs probed for on a preferred scanning channel,
#define SCAN_6GHZ_BSSIDS       9  ///< and on another;
#define SCAN_6GHZ_SSIDS_PSC    2  ///< and its most short SSIDs,
#define SCAN_6GHZ_SSIDS        3

bool iwx_psc(unsigned mhz)
{
    if(mhz < IWX_MHZ_6GHZ || mhz == 5935) return false;

    unsigned n = iwx_mhz_number(mhz);

    return n >= 5 && n <= 229 && (n - 5) % 16 == 0;
}

uint32_t iwx_short_ssid(const uint8_t *ssid, size_t length)
{
    uint32_t crc = 0xFFFFFFFFu;

    for(size_t i = 0; i < length; i++)
    {
        crc ^= ssid[i];

        for(unsigned b = 0; b < 8; b++) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320u : 0);
    }

    return ~crc;
}

/** Appends element @p id of @p length bytes of @p body at @p *at of @p buf: false when it has no room. */
static bool put_element(uint8_t *buf, size_t size, size_t *at, uint8_t id, const uint8_t *body, size_t length)
{
    if(*at + 2 + length > size) return false;

    buf[*at]     = id;
    buf[*at + 1] = (uint8_t)length;
    memcpy(buf + *at + 2, body, length);
    *at += 2 + length;
    return true;
}

/**
 * The probe request the firmware sends, iwx_fill_probe_req(): its header with an empty SSID, which the firmware fills
 * in; by band, 2.4 GHz's eleven rates and the DS Parameter Set the firmware sets, 5 GHz's eight of OFDM with the VHT
 * capabilities, and 6 GHz's eight with the HE 6 GHz Band Capabilities; and for both of the first two the HT
 * capabilities, and for all the HE ones, which are 802.11ax's.
 */
static bool build_probe(struct iwx_scan_probe_req *preq, const iwx_scan_params *p)
{
    static const uint8_t rates_24[8]   = {0x02, 0x04, 0x0B, 0x16, 0x0C, 0x12, 0x18, 0x24};
    static const uint8_t xrates_24[4]  = {0x30, 0x48, 0x60, 0x6C};
    static const uint8_t rates_ofdm[8] = {0x0C, 0x12, 0x18, 0x24, 0x30, 0x48, 0x60, 0x6C};
    uint8_t             *buf           = preq->buf;
    size_t               size = sizeof(preq->buf), at = 24, start;
    uint8_t              e[32], ht[26];
    bool                 has_ht = p->ht && p->ht->ht;

    memset(ht, 0, sizeof(ht));

    if(has_ht)
    {
        ht[0] = (uint8_t)p->ht->capabilities;
        ht[1] = (uint8_t)(p->ht->capabilities >> 8);
        ht[2] = p->ht->ampdu;
        memcpy(ht + 3, p->ht->mcs, 16);
    }

    memset(preq, 0, sizeof(*preq));

    // Management, probe request, to everyone; the duration and the sequence number are the firmware's.
    buf[0] = 0x40;
    memset(buf + 4, 0xFF, 6);
    memcpy(buf + 10, p->mac, 6);
    memset(buf + 16, 0xFF, 6);

    if(!put_element(buf, size, &at, 0, NULL, 0)) return false;

    preq->mac_header.offset = 0;
    preq->mac_header.len    = (uint16_t)at;

    // 2.4 GHz.
    start = at;

    if(!put_element(buf, size, &at, 1, rates_24, sizeof(rates_24)) ||
       !put_element(buf, size, &at, 50, xrates_24, sizeof(xrates_24)))
        return false;

    e[0] = 0;

    if(p->ds_param && !put_element(buf, size, &at, 3, e, 1)) return false;

    if(has_ht && !put_element(buf, size, &at, 45, ht, sizeof(ht))) return false;

    preq->band_data[0].offset = (uint16_t)start;
    preq->band_data[0].len    = (uint16_t)(at - start);

    // 5 GHz.
    start = at;

    if(!put_element(buf, size, &at, 1, rates_ofdm, sizeof(rates_ofdm))) return false;

    if(has_ht && !put_element(buf, size, &at, 45, ht, sizeof(ht))) return false;

    if(p->vht && p->vht->vht)
    {
        uint32_t v = p->vht->capabilities;

        memset(e, 0, 12);
        e[0] = (uint8_t)v;
        e[1] = (uint8_t)(v >> 8);
        e[2] = (uint8_t)(v >> 16);
        e[3] = (uint8_t)(v >> 24);
        e[4] = (uint8_t)p->vht->mcs;
        e[5] = (uint8_t)(p->vht->mcs >> 8);
        e[8] = (uint8_t)p->vht->mcs;
        e[9] = (uint8_t)(p->vht->mcs >> 8);

        if(!put_element(buf, size, &at, 191, e, 12)) return false;
    }

    preq->band_data[1].offset = (uint16_t)start;
    preq->band_data[1].len    = (uint16_t)(at - start);

    // 6 GHz: no HT nor VHT there, the HE 6 GHz Band Capabilities instead.
    start = at;

    if(!put_element(buf, size, &at, 1, rates_ofdm, sizeof(rates_ofdm))) return false;

    if(p->he && p->he->he && p->he->band_6ghz)
    {
        e[0] = 59;
        e[1] = (uint8_t)p->he->band_6ghz;
        e[2] = (uint8_t)(p->he->band_6ghz >> 8);

        if(!put_element(buf, size, &at, 255, e, 3)) return false;
    }

    preq->band_data[2].offset = (uint16_t)start;
    preq->band_data[2].len    = (uint16_t)(at - start);

    // All bands: the HE capabilities, without PPE thresholds.
    start = at;

    if(p->he && p->he->he)
    {
        unsigned maps = 2 + (p->he->phy[0] & 0x08 ? 2 : 0) + (p->he->phy[0] & 0x10 ? 2 : 0);
        size_t   n    = 1 + 6 + 11 + 2 * (size_t)maps;

        e[0] = 35;
        memcpy(e + 1, p->he->mac, 6);
        memcpy(e + 7, p->he->phy, 11);
        e[7 + 6] &= (uint8_t)~0x80;

        for(unsigned i = 0; i < maps; i++)
        {
            e[18 + 2 * i]     = (uint8_t)p->he->mcs[i];
            e[18 + 2 * i + 1] = (uint8_t)(p->he->mcs[i] >> 8);
        }

        if(!put_element(buf, size, &at, 255, e, n)) return false;
    }

    preq->common_data.offset = (uint16_t)start;
    preq->common_data.len    = (uint16_t)(at - start);
    return true;
}

/** A channel's configuration: its band in the flags from version 17, before it in the byte psd_20 takes then. */
static void scan_channel(struct iwx_scan_channel_cfg_umac_v5 *cfg, int cmd_version, unsigned mhz, uint32_t flags)
{
    uint8_t band = iwx_mhz_band(mhz);

    cfg->channel_num   = (uint8_t)iwx_mhz_number(mhz);
    cfg->iter_count    = 1;
    cfg->iter_interval = 0;
    cfg->flags         = flags;

    if(cmd_version >= 17)
    {
        cfg->flags |= (uint32_t)band << IWX_CHAN_CFG_FLAGS_BAND_POS;
        cfg->psd_20 = IWX_SCAN_PSD_RESERVED;
    }
    else
        cfg->psd_20 = band;
}

/**
 * The 6 GHz channels: the reported access points' BSSIDs and short SSIDs, and the SSID named, in the probe
 * parameters; on each channel those of its access points, BSSIDs first, up to iwlwifi's limits, passive past them; a
 * preferred scanning channel without one probed for any network, another left out.
 */
static unsigned scan_6ghz(struct iwx_scan_req_params_v17 *sp, int cmd_version, const iwx_scan_params *p, unsigned limit)
{
    struct iwx_scan_probe_params_v4 *pb    = &sp->probe_params;
    unsigned                         ssids = 0, bssids = 0, count = 0;
    bool                             named   = p->ssid && p->ssid_length;
    uint32_t                         short_n = named ? iwx_short_ssid(p->ssid, p->ssid_length) : 0;

    if(named)
    {
        pb->short_ssid[ssids] = short_n;

        if(p->hidden_6ghz)
        {
            pb->direct_scan[ssids].id  = 0;
            pb->direct_scan[ssids].len = p->ssid_length;
            memcpy(pb->direct_scan[ssids].ssid, p->ssid, p->ssid_length);
        }

        ssids++;
    }

    for(unsigned j = 0; j < p->ap_count; j++)
    {
        const iwx_scan_ap *ap = &p->aps[j];
        unsigned           k;

        if(ap->flags & IWX_SCAN_AP_SHORT_SSID)
        {
            for(k = 0; k < ssids && pb->short_ssid[k] != ap->short_ssid; k++) {}

            if(k == ssids && ssids < IWX_SCAN_SHORT_SSID_MAX_SIZE) pb->short_ssid[ssids++] = ap->short_ssid;
        }

        for(k = 0; k < bssids && memcmp(pb->bssid_array[k], ap->bssid, 6); k++) {}

        if(k == bssids && bssids < IWX_SCAN_BSSID_MAX_SIZE) memcpy(pb->bssid_array[bssids++], ap->bssid, 6);
    }

    pb->short_ssid_num = (uint8_t)ssids;
    pb->bssid_num      = (uint8_t)bssids;

    for(unsigned i = 0; i < p->count && count < limit; i++)
    {
        unsigned mhz        = p->mhz[i];
        bool     psc        = iwx_psc(mhz);
        uint32_t bssid_bits = 0, ssid_bits = 0;
        unsigned n_bssids = 0, n_ssids = 0;
        bool     reported = false, over = false;

        if(mhz < IWX_MHZ_6GHZ) continue;

        for(unsigned j = 0; j < p->ap_count; j++)
        {
            const iwx_scan_ap *ap = &p->aps[j];

            if(ap->mhz != mhz) continue;

            reported = true;

            // Its BSSID, up to the channel's most; then its short SSID; past both, the channel is listened to.
            unsigned k;

            for(k = 0; k < bssids && memcmp(pb->bssid_array[k], ap->bssid, 6); k++) {}

            if(k < bssids && (bssid_bits & 1u << k)) continue;

            if(k < bssids && n_bssids < (psc ? SCAN_6GHZ_BSSIDS_PSC : SCAN_6GHZ_BSSIDS))
            {
                bssid_bits |= 1u << k;
                n_bssids++;
                continue;
            }

            for(k = 0; k < ssids && pb->short_ssid[k] != ap->short_ssid; k++) {}

            if((ap->flags & IWX_SCAN_AP_SHORT_SSID) && k < ssids &&
               n_ssids < (psc ? SCAN_6GHZ_SSIDS_PSC : SCAN_6GHZ_SSIDS))
            {
                if(!(ssid_bits & 1u << k)) n_ssids++;

                ssid_bits |= 1u << k;
                continue;
            }

            over = true;
        }

        // The network named, on every channel probed.
        if(named && (psc || reported)) ssid_bits |= 1;

        // Not a preferred scanning channel, and no access point reported on it: not scanned.
        if(!psc && !reported) continue;

        uint32_t flags = over || (!psc && !(bssid_bits | ssid_bits)) ? IWX_UHB_CHAN_CFG_FLAG_FORCE_PASSIVE
                                                                     : bssid_bits | ssid_bits << 16;

        scan_channel(&sp->channel_params.channel_config[count++], cmd_version, mhz, flags);
    }

    sp->channel_params.flags = named ? 0 : IWX_SCAN_CHANNEL_FLAG_6G_PSC_NO_FILTER;
    return count;
}

size_t iwx_build_scan(struct iwx_scan_req_umac_v17 *cmd, int cmd_version, const iwx_scan_params *p, unsigned *channels)
{
    if(cmd_version < 14 || cmd_version > 17) return 0;

    struct iwx_scan_req_params_v17     *sp    = &cmd->scan_params;
    struct iwx_scan_general_params_v11 *gp    = &sp->general_params;
    bool                                named = p->ssid && p->ssid_length;
    bool                                six   = p->count && p->mhz[0] >= IWX_MHZ_6GHZ;
    unsigned                            limit = p->max_channels < 67 ? p->max_channels : 67;

    memset(cmd, 0, sizeof(*cmd));
    cmd->uid          = 0;
    cmd->ooc_priority = IWX_SCAN_PRIORITY_EXT_6;

    // iwx_scan_umac_flags_v2() and iwx_scan_umac_fill_general_p_v11(): active, unless a channel's rules say otherwise.
    uint16_t flags = IWX_UMAC_SCAN_GEN_FLAGS_V2_PASS_ALL | IWX_UMAC_SCAN_GEN_FLAGS_V2_NTFY_ITER_COMPLETE |
                     IWX_UMAC_SCAN_GEN_FLAGS_V2_ADAPTIVE_DWELL;

    if(named) flags |= IWX_UMAC_SCAN_GEN_FLAGS_V2_USE_ALL_RX_CHAINS;

    if(p->passive_6ghz && !six) flags |= IWX_UMAC_SCAN_GEN_FLAGS_V2_6GHZ_PASSIVE_SCAN;

    gp->flags                                  = flags;
    gp->adwell_default_social_chn              = SCAN_ADWELL_SOCIAL_APS;
    gp->adwell_default_2g                      = SCAN_ADWELL_LB_APS;
    gp->adwell_default_5g                      = SCAN_ADWELL_HB_APS;
    gp->adwell_max_budget                      = named ? SCAN_ADWELL_DIRECTED : SCAN_ADWELL_BUDGET;
    gp->scan_priority                          = IWX_SCAN_PRIORITY_EXT_6;
    gp->active_dwell[IWX_SCAN_LB_LMAC_IDX]     = SCAN_DWELL_ACTIVE;
    gp->passive_dwell[IWX_SCAN_LB_LMAC_IDX]    = SCAN_DWELL_PASSIVE;
    gp->active_dwell[IWX_SCAN_HB_LMAC_IDX]     = SCAN_DWELL_ACTIVE;
    gp->passive_dwell[IWX_SCAN_HB_LMAC_IDX]    = SCAN_DWELL_PASSIVE;
    gp->scan_start_mac_or_link_id              = 0;
    sp->periodic_params.schedule[0].interval   = 0;
    sp->periodic_params.schedule[0].iter_count = 1;

    if(!build_probe(&sp->probe_params.preq, p)) return 0;

    unsigned count = 0;

    if(six)
        count = scan_6ghz(sp, cmd_version, p, limit);
    else
    {
        // The network named, as iwx's direct_scan[0], probed for on every channel; any network besides.
        if(named)
        {
            sp->probe_params.direct_scan[0].id  = 0;
            sp->probe_params.direct_scan[0].len = p->ssid_length;
            memcpy(sp->probe_params.direct_scan[0].ssid, p->ssid, p->ssid_length);
        }

        for(unsigned i = 0; i < p->count && count < limit; i++)
            if(p->mhz[i] < IWX_MHZ_6GHZ)
                scan_channel(&sp->channel_params.channel_config[count++], cmd_version, p->mhz[i], named ? 1 : 0);

        // iwlwifi's passive scan of 6 GHz: its preferred scanning channels, with no flag.
        for(unsigned n = 5; p->passive_6ghz && n <= 229 && count < limit; n += 16)
            scan_channel(&sp->channel_params.channel_config[count++], cmd_version, iwx_mhz(IWX_PHY_BAND_6, n), 0);

        sp->channel_params.flags             = IWX_SCAN_CHANNEL_FLAG_ENABLE_CHAN_ORDER;
        sp->channel_params.n_aps_override[0] = SCAN_N_APS_GO_FRIENDLY;
        sp->channel_params.n_aps_override[1] = SCAN_N_APS_SOCIAL_CHS;
    }

    sp->channel_params.count = (uint8_t)count;

    if(channels) *channels = count;

    return count ? sizeof(*cmd) : 0;
}