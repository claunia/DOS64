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
 * Ported from OpenBSD's if_iwx.c 1.230: iwx_phy_ctxt_cmd_v3_v4() and iwx_phy_ctxt_cmd_uhb_v3_v4() for a 20 MHz
 * channel, iwx_phy_send_rlc(), iwx_mac_ctxt_cmd_common() and iwx_mac_ctxt_cmd() in monitor mode, iwx_binding_cmd(),
 * iwx_add_sta_cmd() for the monitor's station, iwx_enable_txq()'s command, iwx_fill_sf_command() without a network,
 * and iwx_tx_fill_cmd() and iwx_tx() for a management frame sent at a legacy rate. Each builds the command's bytes,
 * which iwx.c sends.
 */

#include <string.h>

#include "iwx.h"

static void set_command(iwx_command *c, uint32_t id, const void *data, size_t length)
{
    c->id     = id;
    c->length = (uint16_t)length;
    memcpy(c->data, data, length);
}

static bool is_2ghz(unsigned channel) { return channel <= 14; }

bool iwx_build_phy_context(iwx_command *c, uint32_t action, unsigned channel, uint8_t valid_rx_ant, bool uhb, bool cdb,
                           int cmd_version, bool rlc_v2)
{
    if(cmd_version != 3 && cmd_version != 4) return false;

    uint32_t id_and_color = IWX_FW_CMD_ID_AND_COLOR(IWX_PHY_ID, IWX_COLOR);
    uint32_t lmac_id      = is_2ghz(channel) || !cdb ? IWX_LMAC_24G_INDEX : IWX_LMAC_5G_INDEX;
    uint8_t  band         = is_2ghz(channel) ? IWX_PHY_BAND_24 : IWX_PHY_BAND_5;

    // One chain, idle and active, as iwx_auth() adds it; the chains are the RLC command's when it is of version 2.
    uint32_t rxchain = rlc_v2 ? 0
                              : (uint32_t)valid_rx_ant << IWX_PHY_RX_CHAIN_VALID_POS | 1u << IWX_PHY_RX_CHAIN_CNT_POS |
                                    1u << IWX_PHY_RX_CHAIN_MIMO_CNT_POS;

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
        cmd.ci.width     = IWX_PHY_VHT_CHANNEL_MODE20;
        cmd.ci.ctrl_pos  = IWX_PHY_VHT_CTRL_POS_1_BELOW;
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
        cmd.ci.width     = IWX_PHY_VHT_CHANNEL_MODE20;
        cmd.ci.ctrl_pos  = IWX_PHY_VHT_CTRL_POS_1_BELOW;
        cmd.rxchain_info = rxchain;
        set_command(c, IWX_PHY_CONTEXT_CMD, &cmd, sizeof(cmd));
    }

    return true;
}

void iwx_build_rlc(iwx_command *c, uint8_t valid_rx_ant)
{
    struct iwx_rlc_config_cmd cmd;

    memset(&cmd, 0, sizeof(cmd));
    cmd.phy_id            = IWX_PHY_ID;
    cmd.rlc.rx_chain_info = (uint32_t)valid_rx_ant << IWX_PHY_RX_CHAIN_VALID_POS | 1u << IWX_PHY_RX_CHAIN_CNT_POS |
                            1u << IWX_PHY_RX_CHAIN_MIMO_CNT_POS;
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

void iwx_build_binding(iwx_command *c, uint32_t action, unsigned channel, bool cdb)
{
    struct iwx_binding_cmd cmd;

    memset(&cmd, 0, sizeof(cmd));
    cmd.id_and_color = IWX_FW_CMD_ID_AND_COLOR(IWX_PHY_ID, IWX_COLOR);
    cmd.action       = action;
    cmd.phy          = IWX_FW_CMD_ID_AND_COLOR(IWX_PHY_ID, IWX_COLOR);
    cmd.macs[0]      = IWX_FW_CMD_ID_AND_COLOR(IWX_MAC_ID, IWX_COLOR);

    for(int i = 1; i < IWX_MAX_MACS_IN_BINDING; i++) cmd.macs[i] = IWX_FW_CTXT_INVALID;

    cmd.lmac_id = is_2ghz(channel) || !cdb ? IWX_LMAC_24G_INDEX : IWX_LMAC_5G_INDEX;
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

void iwx_build_sf_full_on(iwx_command *c)
{
    static const uint32_t timeouts[IWX_SF_NUM_SCENARIO][IWX_SF_NUM_TIMEOUT_TYPES] = {
        {IWX_SF_SINGLE_UNICAST_AGING_TIMER_DEF, IWX_SF_SINGLE_UNICAST_IDLE_TIMER_DEF},
        {   IWX_SF_AGG_UNICAST_AGING_TIMER_DEF,    IWX_SF_AGG_UNICAST_IDLE_TIMER_DEF},
        {         IWX_SF_MCAST_AGING_TIMER_DEF,          IWX_SF_MCAST_IDLE_TIMER_DEF},
        {            IWX_SF_BA_AGING_TIMER_DEF,             IWX_SF_BA_IDLE_TIMER_DEF},
        {         IWX_SF_TX_RE_AGING_TIMER_DEF,          IWX_SF_TX_RE_IDLE_TIMER_DEF},
    };
    struct iwx_sf_cfg_cmd cmd;

    // Without a network: the scan's watermark, and MIMO2's for full on.
    memset(&cmd, 0, sizeof(cmd));
    cmd.state                           = IWX_SF_FULL_ON;
    cmd.watermark[IWX_SF_LONG_DELAY_ON] = IWX_SF_W_MARK_SCAN;
    cmd.watermark[IWX_SF_FULL_ON]       = IWX_SF_W_MARK_MIMO2;

    for(int i = 0; i < IWX_SF_NUM_SCENARIO; i++)
        for(int j = 0; j < IWX_SF_NUM_TIMEOUT_TYPES; j++) cmd.long_delay_timeouts[i][j] = IWX_SF_LONG_DELAY_AGING_TIMER;

    memcpy(cmd.full_on_timeouts, timeouts, sizeof(timeouts));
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

size_t iwx_build_tx(uint8_t *command, bool gen3, const uint8_t *frame, size_t header, size_t length,
                    uint32_t rate_n_flags)
{
    // Its rate, unencrypted; the MAC header's size in words, padded to 4 bytes in the command.
    uint32_t flags          = IWX_TX_FLAGS_CMD_RATE | IWX_TX_FLAGS_ENCRYPT_DIS;
    uint32_t offload_assist = IWX_TX_CMD_OFFLD_MH_SIZE((header / 2) & IWX_TX_CMD_OFFLD_MH_MASK);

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
    return sizeof(tx);
}