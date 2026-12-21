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
 * @file station_tests.cpp
 * @brief Tests of IWX.SYS's station: the access point's frames read, and the commands of iwx_auth(), iwx_run(),
 * iwx_run_stop() and iwx_deauth() and the TX command of a data frame, against the firmware's structures.
 */

#include <gtest/gtest.h>

#include <cstddef>
#include <cstring>
#include <vector>

#include "iwx.h"

namespace
{

template <typename T>
T as(const iwx_command &c)
{
    T t;

    EXPECT_EQ(c.length, sizeof(T));
    memcpy(&t, c.data, sizeof(T));
    return t;
}

uint32_t u32(const uint8_t *p) { return uint32_t(p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24); }

uint16_t u16(const uint8_t *p) { return uint16_t(p[0] | p[1] << 8); }

const uint8_t own[6]   = {0x00, 0x1B, 0x21, 0x33, 0x44, 0x55};
const uint8_t bssid[6] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x66};

/** An 802.11g access point: 1, 2, 5.5 and 11 Mbit/s basic, then the OFDM rates; DTIM 2, the next in 1. */
iwx_bss access_point()
{
    iwx_bss       b;
    const uint8_t rates[] = {0x82, 0x84, 0x8B, 0x96, 0x0C, 0x12, 0x18, 0x24, 0x30, 0x48, 0x60, 0x6C};

    memset(&b, 0, sizeof(b));
    memcpy(b.bssid, bssid, 6);
    b.interval     = 100;
    b.capabilities = 0x0431;  // ESS, privacy, short preamble, short slot.
    b.dtim_period  = 2;
    b.dtim_count   = 1;
    memcpy(b.rates, rates, sizeof(rates));
    b.rate_count = sizeof(rates);
    b.aid        = 5;
    b.tsf        = 0x123456789ull;
    b.rx_time    = 1000000;
    return b;
}

/** A frame of @p subtype from the access point to @p to, of the elements @p body after @p fixed bytes of fields. */
std::vector<uint8_t> management(unsigned subtype, const uint8_t *to, std::vector<uint8_t> body)
{
    std::vector<uint8_t> f(24, 0);

    f[0] = uint8_t(subtype << 4);
    memcpy(&f[4], to, 6);
    memcpy(&f[10], bssid, 6);
    memcpy(&f[16], bssid, 6);
    f.insert(f.end(), body.begin(), body.end());
    return f;
}

/** A data frame to the access point: @p protect sets its Protected bit, @p body follows its header. */
std::vector<uint8_t> data(bool protect, std::vector<uint8_t> body)
{
    std::vector<uint8_t> f(24, 0);

    f[0] = 0x08;
    f[1] = uint8_t(0x01 | (protect ? 0x40 : 0));
    memcpy(&f[4], bssid, 6);
    memcpy(&f[10], own, 6);
    memcpy(&f[16], bssid, 6);
    f.insert(f.end(), body.begin(), body.end());
    return f;
}

}  // namespace

TEST(IwxStation, ABeaconTellsTheTimingAndRates)
{
    // Timestamp, interval 100, capabilities; SSID, rates, DS, TIM (count 1, period 3), ERP with protection, more rates.
    std::vector<uint8_t> fields   = {0x89, 0x67, 0x45, 0x23, 0x01, 0, 0, 0, 100, 0, 0x31, 0x04};
    std::vector<uint8_t> elements = {0, 2, 'A', 'B', 1, 4,  0x82, 0x84, 0x8B, 0x96, 3,    1,    6,   5,
                                     4, 1, 3,   0,   0, 42, 1,    0x02, 50,   3,    0x0C, 0x18, 0xFF};

    fields.insert(fields.end(), elements.begin(), elements.end());

    std::vector<uint8_t> f = management(8, (const uint8_t *)"\xFF\xFF\xFF\xFF\xFF\xFF", fields);
    iwx_bss              b;

    memset(&b, 0, sizeof(b));
    ASSERT_TRUE(iwx_parse_beacon(f.data(), f.size(), 4242, &b));
    EXPECT_EQ(memcmp(b.bssid, bssid, 6), 0);
    EXPECT_EQ(b.tsf, 0x123456789ull);
    EXPECT_EQ(b.rx_time, 4242u);
    EXPECT_EQ(b.interval, 100);
    EXPECT_EQ(b.capabilities, 0x0431);
    EXPECT_EQ(b.dtim_count, 1);
    EXPECT_EQ(b.dtim_period, 3);
    EXPECT_TRUE(b.protection);

    // The BSS membership selector, 0xFF, is no rate.
    ASSERT_EQ(b.rate_count, 6);
    EXPECT_EQ(b.rates[0], 0x82);
    EXPECT_EQ(b.rates[5], 0x18);

    // A probe response has no TIM; another frame is none.
    f[0] = 0x50;
    memset(&b, 0, sizeof(b));
    ASSERT_TRUE(iwx_parse_beacon(f.data(), f.size(), 0, &b));
    EXPECT_EQ(b.dtim_period, 0);
    EXPECT_TRUE(b.protection);

    f[0] = 0x40;
    EXPECT_FALSE(iwx_parse_beacon(f.data(), f.size(), 0, &b));
}

TEST(IwxStation, TheAssociationResponseTellsTheAid)
{
    // Capabilities, status 0, AID with its two top bits; the rates.
    std::vector<uint8_t> f = management(1, own, {0x31, 0x04, 0, 0, 0x05, 0xC0, 1, 2, 0x82, 0x0C});
    iwx_bss              b;
    uint16_t             status = 0xFFFF;

    memset(&b, 0, sizeof(b));
    ASSERT_TRUE(iwx_parse_assoc_response(f.data(), f.size(), &status, &b));
    EXPECT_EQ(status, 0);
    EXPECT_EQ(b.aid, 5);
    EXPECT_EQ(b.rate_count, 2);
    EXPECT_EQ(b.capabilities, 0x0431);

    // Refused: no AID taken.
    f[26] = 17;
    memset(&b, 0, sizeof(b));
    ASSERT_TRUE(iwx_parse_assoc_response(f.data(), f.size(), &status, &b));
    EXPECT_EQ(status, 17);
    EXPECT_EQ(b.aid, 0);

    // A reassociation response too; an authentication is none.
    f[0] = 0x30;
    EXPECT_TRUE(iwx_parse_assoc_response(f.data(), f.size(), &status, &b));
    f[0] = 0xB0;
    EXPECT_FALSE(iwx_parse_assoc_response(f.data(), f.size(), &status, &b));
}

TEST(IwxStation, AckRatesAddTheMandatoryOnes)
{
    iwx_bss  b = access_point();
    uint32_t cck, ofdm;

    // 1 to 11 Mbit/s basic at 2.4 GHz; no basic OFDM rate: 6 Mbit/s only.
    iwx_ack_rates(&b, 2437, &cck, &ofdm);
    EXPECT_EQ(cck, 0x0Fu);
    EXPECT_EQ(ofdm, 0x01u);

    // 6, 12 and 24 Mbit/s basic at 5 GHz, in the 11a set's order: bits 0, 2 and 4; CCK only 1 Mbit/s.
    const uint8_t a[] = {0x8C, 0x12, 0x98, 0x24, 0xB0, 0x48, 0x60, 0x6C};

    memcpy(b.rates, a, sizeof(a));
    b.rate_count = sizeof(a);
    iwx_ack_rates(&b, 5180, &cck, &ofdm);
    EXPECT_EQ(cck, 0x01u);
    EXPECT_EQ(ofdm, 0x15u);

    // Only 24 Mbit/s basic: 12 and 6 below it answer too; only 2 Mbit/s: 1 too.
    const uint8_t c[] = {0x84, 0x0C, 0xB0};

    memcpy(b.rates, c, sizeof(c));
    b.rate_count = sizeof(c);
    iwx_ack_rates(&b, 2412, &cck, &ofdm);
    EXPECT_EQ(cck, 0x03u);
    EXPECT_EQ(ofdm, 0x15u);
}

TEST(IwxStation, TheStationsMacContext)
{
    iwx_command c;
    iwx_bss     b = access_point();

    // The firmware's layout: the common part, the five ACs, the station's data.
    EXPECT_EQ(offsetof(iwx_mac_ctx_cmd, filter_flags), 52u);
    EXPECT_EQ(offsetof(iwx_mac_ctx_cmd, ac), 60u);
    EXPECT_EQ(offsetof(iwx_mac_ctx_cmd, sta), 100u);
    EXPECT_EQ(sizeof(iwx_mac_data_sta), 44u);

    iwx_build_station_mac(&c, IWX_FW_CTXT_ACTION_ADD, own, &b, 2437, false);
    EXPECT_EQ(c.id, uint32_t(IWX_MAC_CONTEXT_CMD));

    const uint8_t *p = c.data;

    EXPECT_EQ(u32(p + 4), uint32_t(IWX_FW_CTXT_ACTION_ADD));
    EXPECT_EQ(u32(p + 8), uint32_t(IWX_FW_MAC_TYPE_BSS_STA));
    EXPECT_EQ(memcmp(p + 16, own, 6), 0);
    EXPECT_EQ(memcmp(p + 24, bssid, 6), 0);
    EXPECT_EQ(u32(p + 32), 0x0Fu);  // CCK ack rates.
    EXPECT_EQ(u32(p + 36), 0x01u);  // OFDM ack rates.
    EXPECT_EQ(u32(p + 44), uint32_t(IWX_MAC_FLG_SHORT_PREAMBLE));
    EXPECT_EQ(u32(p + 48), uint32_t(IWX_MAC_FLG_SHORT_SLOT));
    EXPECT_EQ(u32(p + 52), uint32_t(IWX_MAC_FILTER_ACCEPT_GRP | IWX_MAC_FILTER_IN_BEACON));

    // Best effort: CWmin 15, CWmax 1023, AIFSN 3, on its FIFO; voice: 3, 7, 2, TXOP 1504 us.
    const uint8_t *be = p + 60 + 8 * IWX_GEN2_EDCA_TX_FIFO_BE;
    const uint8_t *vo = p + 60 + 8 * IWX_GEN2_EDCA_TX_FIFO_VO;

    EXPECT_EQ(u16(be), 15);
    EXPECT_EQ(u16(be + 2), 1023);
    EXPECT_EQ(be[4], 3);
    EXPECT_EQ(be[5], 1 << IWX_GEN2_EDCA_TX_FIFO_BE);
    EXPECT_EQ(u16(be + 6), 0);
    EXPECT_EQ(u16(vo), 3);
    EXPECT_EQ(u16(vo + 2), 7);
    EXPECT_EQ(vo[4], 2);
    EXPECT_EQ(u16(vo + 6), 1504);

    // Not associated: no DTIM time yet, the interval and the DTIM interval told.
    EXPECT_EQ(u32(p + 100), 0u);
    EXPECT_EQ(u32(p + 104), 0u);
    EXPECT_EQ(u32(p + 116), 100u);
    EXPECT_EQ(u32(p + 124), 200u);
    EXPECT_EQ(u32(p + 132), 10u);
    EXPECT_EQ(u32(p + 136), 5u);

    // Associated: the next DTIM, one beacon interval after the beacon heard, in the device's time and in the TSF.
    iwx_build_station_mac(&c, IWX_FW_CTXT_ACTION_MODIFY, own, &b, 2437, true);

    iwx_mac_ctx_cmd m = as<iwx_mac_ctx_cmd>(c);

    EXPECT_EQ(m.sta.is_assoc, 1u);
    EXPECT_EQ(m.sta.dtim_time, 1000000u + 102400u);
    EXPECT_EQ(m.sta.dtim_tsf, 0x123456789ull + 102400u);
    EXPECT_EQ(m.sta.assoc_beacon_arrive_time, 1000000u);
    EXPECT_EQ(m.sta.assoc_id, 5u);

    // Removed: only its ID and the action.
    iwx_build_station_mac(&c, IWX_FW_CTXT_ACTION_REMOVE, own, &b, 2437, false);
    m = as<iwx_mac_ctx_cmd>(c);
    EXPECT_EQ(m.action, uint32_t(IWX_FW_CTXT_ACTION_REMOVE));
    EXPECT_EQ(m.mac_type, 0u);

    // At 5 GHz the slot is short whatever the capabilities say; an 11b network takes the DSSS parameters.
    b.capabilities = 0x0001;
    iwx_build_station_mac(&c, IWX_FW_CTXT_ACTION_ADD, own, &b, 5180, false);
    m = as<iwx_mac_ctx_cmd>(c);
    EXPECT_EQ(m.short_slot, uint32_t(IWX_MAC_FLG_SHORT_SLOT));
    EXPECT_EQ(m.cck_short_preamble, 0u);

    b.rate_count = 4;
    iwx_build_station_mac(&c, IWX_FW_CTXT_ACTION_ADD, own, &b, 2412, false);
    m = as<iwx_mac_ctx_cmd>(c);
    EXPECT_EQ(m.ac[IWX_GEN2_EDCA_TX_FIFO_BE].cw_min, 31);
    EXPECT_EQ(m.ac[IWX_GEN2_EDCA_TX_FIFO_VI].edca_txop, 188 * 32);
}

TEST(IwxStation, TheAccessPointsStation)
{
    iwx_command c;

    iwx_build_ap_station(&c, bssid, false, nullptr, nullptr);
    EXPECT_EQ(c.id, uint32_t(IWX_ADD_STA));
    ASSERT_EQ(c.length, 48u);

    // add_modify, the MAC's ID, the address, the station's ID, its flags' mask, its type.
    EXPECT_EQ(c.data[0], 0);
    EXPECT_EQ(u32(c.data + 4), uint32_t(IWX_FW_CMD_ID_AND_COLOR(IWX_MAC_ID, IWX_COLOR)));
    EXPECT_EQ(memcmp(c.data + 8, bssid, 6), 0);
    EXPECT_EQ(c.data[16], IWX_STATION_ID);
    EXPECT_EQ(u32(c.data + 24), uint32_t(IWX_STA_FLG_FAT_EN_MSK | IWX_STA_FLG_MIMO_EN_MSK));
    EXPECT_EQ(c.data[35], IWX_STA_LINK);

    // Modified: no address.
    iwx_build_ap_station(&c, bssid, true, nullptr, nullptr);
    EXPECT_EQ(c.data[0], 1);
    EXPECT_EQ(c.data[8], 0);

    // Drained, flushed, removed.
    iwx_build_drain(&c, IWX_STATION_ID, true);

    iwx_add_sta_cmd d = as<iwx_add_sta_cmd>(c);

    EXPECT_EQ(d.add_modify, IWX_STA_MODE_MODIFY);
    EXPECT_EQ(d.station_flags, uint32_t(IWX_STA_FLG_DRAIN_FLOW));
    EXPECT_EQ(d.station_flags_msk, uint32_t(IWX_STA_FLG_DRAIN_FLOW));

    iwx_build_flush(&c, 2, 0xFFFF);
    EXPECT_EQ(c.id, uint32_t(IWX_TXPATH_FLUSH));

    iwx_tx_path_flush_cmd f = as<iwx_tx_path_flush_cmd>(c);

    EXPECT_EQ(f.sta_id, 2u);
    EXPECT_EQ(f.tid_mask, 0xFFFF);

    iwx_build_remove_station(&c, IWX_STATION_ID);
    EXPECT_EQ(c.id, uint32_t(IWX_REMOVE_STA));
    EXPECT_EQ(c.length, 4u);
}

TEST(IwxStation, QueueRemovedOfEitherVersion)
{
    iwx_command c;

    ASSERT_TRUE(iwx_build_queue_remove(&c, 3, IWX_STATION_ID, IWX_MGMT_TID));
    EXPECT_EQ(c.id, uint32_t(IWX_WIDE_ID(IWX_DATA_PATH_GROUP, IWX_SCD_QUEUE_CONFIG_CMD)));

    iwx_scd_queue_cfg_cmd q = as<iwx_scd_queue_cfg_cmd>(c);

    EXPECT_EQ(q.operation, uint32_t(IWX_SCD_QUEUE_REMOVE));
    EXPECT_EQ(q.u.remove.sta_mask, 1u);
    EXPECT_EQ(q.u.remove.tid, IWX_MGMT_TID);

    ASSERT_TRUE(iwx_build_queue_remove(&c, IWX_FW_CMD_VER_UNKNOWN, 2, IWX_MGMT_TID));

    iwx_tx_queue_cfg_cmd v0 = as<iwx_tx_queue_cfg_cmd>(c);

    EXPECT_EQ(v0.sta_id, 2);
    EXPECT_EQ(v0.flags, 0);
    EXPECT_FALSE(iwx_build_queue_remove(&c, 2, 0, 0));
}

TEST(IwxStation, SessionProtection)
{
    iwx_command c;

    iwx_build_session_protection(&c, IWX_FW_CTXT_ACTION_ADD, 900);
    EXPECT_EQ(c.id, uint32_t(IWX_WIDE_ID(IWX_MAC_CONF_GROUP, IWX_SESSION_PROTECTION_CMD)));
    ASSERT_EQ(c.length, 24u);
    EXPECT_EQ(u32(c.data), uint32_t(IWX_FW_CMD_ID_AND_COLOR(IWX_MAC_ID, IWX_COLOR)));
    EXPECT_EQ(u32(c.data + 4), uint32_t(IWX_FW_CTXT_ACTION_ADD));
    EXPECT_EQ(u32(c.data + 8), uint32_t(IWX_SESSION_PROTECT_CONF_ASSOC));
    EXPECT_EQ(u32(c.data + 12), 900u);

    iwx_build_session_protection(&c, IWX_FW_CTXT_ACTION_REMOVE, 900);
    EXPECT_EQ(u32(c.data + 4), uint32_t(IWX_FW_CTXT_ACTION_REMOVE));
    EXPECT_EQ(u32(c.data + 12), 0u);
}

TEST(IwxStation, RateScalingOfANonHtNode)
{
    iwx_command c;
    iwx_bss     b = access_point();

    EXPECT_EQ(offsetof(iwx_tlc_config_cmd_v3, non_ht_rates), 10u);
    EXPECT_EQ(offsetof(iwx_tlc_config_cmd_v4, non_ht_rates), 10u);

    ASSERT_TRUE(iwx_build_tlc(&c, 4, &b, nullptr, nullptr, nullptr));
    EXPECT_EQ(c.id, uint32_t(IWX_WIDE_ID(IWX_DATA_PATH_GROUP, IWX_TLC_MNG_CONFIG_CMD)));

    iwx_tlc_config_cmd_v4 t = as<iwx_tlc_config_cmd_v4>(c);

    EXPECT_EQ(t.sta_id, IWX_STATION_ID);
    EXPECT_EQ(t.mode, IWX_TLC_MNG_MODE_NON_HT);
    EXPECT_EQ(t.max_ch_width, IWX_TLC_MNG_CH_WIDTH_20MHZ);
    EXPECT_EQ(t.chains, IWX_TLC_MNG_CHAIN_A_MSK);
    EXPECT_EQ(t.non_ht_rates, 0x0FFF);  // All twelve of 11g.
    EXPECT_EQ(t.max_mpdu_len, IWX_MAX_LEN);

    // The third version for any other; only OFDM rates at 5 GHz: bits 4 and up.
    const uint8_t a[] = {0x8C, 0x12, 0x98};

    memcpy(b.rates, a, sizeof(a));
    b.rate_count = sizeof(a);
    ASSERT_TRUE(iwx_build_tlc(&c, 3, &b, nullptr, nullptr, nullptr));

    iwx_tlc_config_cmd_v3 v3 = as<iwx_tlc_config_cmd_v3>(c);

    EXPECT_EQ(v3.non_ht_rates, 0x0070);
    EXPECT_EQ(v3.max_mpdu_len, IWX_MAX_LEN);

    b.rate_count = 0;
    EXPECT_FALSE(iwx_build_tlc(&c, 4, &b, nullptr, nullptr, nullptr));
}

TEST(IwxStation, GroupFramesPowerAndSmartFifo)
{
    iwx_command c, d;
    iwx_bss     b = access_point();

    iwx_build_mcast_filter(&c, bssid);
    EXPECT_EQ(c.id, uint32_t(IWX_MCAST_FILTER_CMD));
    ASSERT_EQ(c.length, 12u);
    EXPECT_EQ(c.data[0], 1);  // filter_own
    EXPECT_EQ(c.data[3], 1);  // pass_all
    EXPECT_EQ(memcmp(c.data + 4, bssid, 6), 0);

    iwx_build_power(&d, &c, &b);
    EXPECT_EQ(d.id, uint32_t(IWX_POWER_TABLE_CMD));
    EXPECT_EQ(u16(d.data), 0);
    EXPECT_EQ(c.id, uint32_t(IWX_MAC_PM_POWER_TABLE));

    iwx_mac_power_cmd p = as<iwx_mac_power_cmd>(c);

    EXPECT_EQ(p.flags, 0);
    EXPECT_EQ(p.keep_alive_seconds, 25);

    iwx_build_sf(&c, IWX_SF_FULL_ON, true, 0);

    iwx_sf_cfg_cmd s = as<iwx_sf_cfg_cmd>(c);

    EXPECT_EQ(s.watermark[IWX_SF_FULL_ON], uint32_t(IWX_SF_W_MARK_LEGACY));
    EXPECT_EQ(s.full_on_timeouts[0][0], uint32_t(IWX_SF_SINGLE_UNICAST_AGING_TIMER));

    iwx_build_sf(&c, IWX_SF_INIT_OFF, false, 0);
    s = as<iwx_sf_cfg_cmd>(c);
    EXPECT_EQ(s.state, uint32_t(IWX_SF_INIT_OFF));
    EXPECT_EQ(s.watermark[IWX_SF_FULL_ON], uint32_t(IWX_SF_W_MARK_MIMO2));
    EXPECT_EQ(s.full_on_timeouts[0][0], uint32_t(IWX_SF_SINGLE_UNICAST_AGING_TIMER_DEF));
}

TEST(IwxStation, DataFramesAtTheFirmwaresRate)
{
    // A protected data frame: rate scaling, sent as given, not encrypted by the firmware without its key.
    std::vector<uint8_t> f = data(true, std::vector<uint8_t>(40, 0x5A));
    uint32_t             rate_n_flags;
    uint32_t             flags = iwx_tx_flags(f.data(), f.size(), true, 2, 48, 2, &rate_n_flags);

    EXPECT_EQ(flags, 0u);
    EXPECT_EQ(rate_n_flags, 0u);

    uint8_t cmd[128];
    size_t  size = iwx_build_tx(cmd, true, f.data(), 24, f.size(), rate_n_flags, flags, false);

    iwx_tx_cmd_gen3 t;

    memcpy(&t, cmd, sizeof(t));
    EXPECT_EQ(t.len, f.size());
    EXPECT_EQ(t.flags, IWX_TX_FLAGS_ENCRYPT_DIS);
    EXPECT_EQ(t.rate_n_flags, 0u);
    EXPECT_EQ(memcmp(cmd + size, f.data(), 24), 0);
    EXPECT_EQ(cmd[size + 1] & 0x40, 0x40);

    // Without rate scaling: the layer's rate, 24 Mbit/s.
    flags = iwx_tx_flags(f.data(), f.size(), false, 2, 48, 2, &rate_n_flags);
    EXPECT_EQ(flags, uint32_t(IWX_TX_FLAGS_CMD_RATE));
    EXPECT_EQ(rate_n_flags, uint32_t(IWX_RATE_MCS_ANT_A_MSK | IWX_RATE_MCS_LEGACY_OFDM_MSK | 4));

    // An EAPOL frame in the clear goes at high priority.
    f     = data(false, {0xAA, 0xAA, 0x03, 0x00, 0x00, 0x00, 0x88, 0x8E, 0x02, 0x03});
    flags = iwx_tx_flags(f.data(), f.size(), true, 2, 48, 2, &rate_n_flags);
    EXPECT_EQ(flags, uint32_t(IWX_TX_FLAGS_HIGH_PRI));

    // Management frames at the basic rate given.
    std::vector<uint8_t> auth = management(11, bssid, {0, 0, 1, 0, 0, 0});

    flags = iwx_tx_flags(auth.data(), auth.size(), true, 2, 48, 2, &rate_n_flags);
    EXPECT_EQ(flags, uint32_t(IWX_TX_FLAGS_CMD_RATE));
    EXPECT_EQ(rate_n_flags, uint32_t(IWX_RATE_MCS_ANT_A_MSK | IWX_RATE_MCS_CCK_MSK));
}

TEST(IwxStation, AQosHeaderIsPadded)
{
    // A QoS data frame's header has 26 bytes: padded to 28 in the command, its size told in words.
    std::vector<uint8_t> f = data(false, {0, 0, 1, 2, 3, 4});

    f[0] = 0x88;
    ASSERT_EQ(iwx_header_length(f.data()), 26u);

    uint8_t cmd[128];

    memset(cmd, 0xEE, sizeof(cmd));

    size_t size = iwx_build_tx(cmd, false, f.data(), 26, f.size(), 0, 0, false);

    iwx_tx_cmd_gen2 g;

    memcpy(&g, cmd, sizeof(g));
    EXPECT_EQ(g.offload_assist, uint16_t(IWX_TX_CMD_OFFLD_MH_SIZE(13) | IWX_TX_CMD_OFFLD_PAD));
    EXPECT_EQ(cmd[size + 26], 0);
    EXPECT_EQ(cmd[size + 27], 0);
}