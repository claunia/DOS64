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
 * @file aggtx_tests.cpp
 * @brief Tests of IWX.SYS's A-MPDUs sent (D355): the frames a TID's queue takes, the queue's SCD_QUEUE_CONFIG, the
 * protection of management frames the association asks for and the pairwise key's flag of it, the TX responses' SSN
 * and the compressed Block Ack notifications read as OpenBSD's iwx_rx_tx_cmd() and iwx_rx_compressed_ba() read them,
 * and the ring's slots they free.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "iwx.h"

namespace
{

/** A QoS data frame to the access point, of @p tid, with @p fc0 and @p fc1 as its frame control. */
std::vector<uint8_t> qos_frame(unsigned tid, uint8_t fc0 = 0x88, uint8_t fc1 = 0x01, uint8_t to = 0x02)
{
    std::vector<uint8_t> f(26 + 8, 0);

    f[0]  = fc0;
    f[1]  = fc1;
    f[4]  = to;
    f[24] = (uint8_t)tid;
    return f;
}

TEST(IwxAggregation, QosDataOfTidsZeroToSevenTakeTheirQueue)
{
    for(unsigned tid = 0; tid < 8; tid++)
    {
        auto f = qos_frame(tid);
        EXPECT_EQ(iwx_agg_tid(f.data(), f.size()), (int)tid);
    }

    // Protected, as the layer gives it with its CCMP header: the TID is still the QoS Control's.
    auto p = qos_frame(5, 0x88, 0x41);
    EXPECT_EQ(iwx_agg_tid(p.data(), p.size()), 5);
}

TEST(IwxAggregation, OtherFramesStayOnTheStationsQueue)
{
    auto null = qos_frame(0, 0xC8);  // QoS Null.
    EXPECT_EQ(iwx_agg_tid(null.data(), null.size()), -1);

    auto plain = qos_frame(0, 0x08);  // Data without QoS.
    EXPECT_EQ(iwx_agg_tid(plain.data(), plain.size()), -1);

    auto group = qos_frame(0, 0x88, 0x01, 0x01);  // To a group address.
    EXPECT_EQ(iwx_agg_tid(group.data(), group.size()), -1);

    auto high = qos_frame(9);  // TIDs 8 to 15 are not of EDCA.
    EXPECT_EQ(iwx_agg_tid(high.data(), high.size()), -1);

    auto mgmt = qos_frame(0, 0xD0);  // An action frame.
    EXPECT_EQ(iwx_agg_tid(mgmt.data(), mgmt.size()), -1);

    auto shortf = qos_frame(0);
    EXPECT_EQ(iwx_agg_tid(shortf.data(), 25), -1);
}

TEST(IwxAggregation, FourAddressFramesHaveTheirQosControlLater)
{
    auto f = qos_frame(0, 0x88, 0x03);

    f.resize(40);
    f[24] = 0;
    f[30] = 6;
    EXPECT_EQ(iwx_agg_tid(f.data(), f.size()), 6);
}

TEST(IwxAggregation, TheQueueOfATidIsAskedForItsStation)
{
    iwx_command c;

    ASSERT_TRUE(iwx_build_queue(&c, 3, IWX_STATION_ID, 0, 256, 0x1000, 0x2000));
    EXPECT_EQ(c.id, uint32_t(IWX_WIDE_ID(IWX_DATA_PATH_GROUP, IWX_SCD_QUEUE_CONFIG_CMD)));

    iwx_scd_queue_cfg_cmd q;

    ASSERT_EQ(c.length, sizeof(q));
    memcpy(&q, c.data, sizeof(q));
    EXPECT_EQ(q.operation, uint32_t(IWX_SCD_QUEUE_ADD));
    EXPECT_EQ(q.u.add.sta_mask, 1u << IWX_STATION_ID);
    EXPECT_EQ(q.u.add.tid, 0);
    EXPECT_EQ(q.u.add.tfdq_dram_addr, 0x1000u);
    EXPECT_EQ(q.u.add.bc_dram_addr, 0x2000u);

    ASSERT_TRUE(iwx_build_queue_remove(&c, 3, IWX_STATION_ID, 0));
    memcpy(&q, c.data, sizeof(q));
    EXPECT_EQ(q.operation, uint32_t(IWX_SCD_QUEUE_REMOVE));
    EXPECT_EQ(q.u.remove.tid, 0);
}

/** An association request with the RSN element @p rsn, after the SSID's, of a reassociation with @p re. */
std::vector<uint8_t> assoc(const std::vector<uint8_t> &rsn, bool re = false)
{
    std::vector<uint8_t> f(24 + 4 + (re ? 6 : 0), 0);

    f[0] = re ? 0x20 : 0x00;

    for(uint8_t b : {0, 4, 0x48, 0x6F, 0x6D, 0x65}) f.push_back(b);

    f.push_back(48);
    f.push_back((uint8_t)rsn.size());
    f.insert(f.end(), rsn.begin(), rsn.end());
    return f;
}

TEST(IwxAggregation, TheAssociationTellsWhetherManagementFramesAreProtected)
{
    // Version 1, CCMP, one pairwise cipher, one AKM (SAE), and the capabilities.
    std::vector<uint8_t> sae  = {1, 0, 0x00, 0x0F, 0xAC, 4, 1, 0, 0x00, 0x0F, 0xAC, 4, 1, 0, 0x00, 0x0F, 0xAC, 8};
    auto                 mfpc = sae;
    auto                 none = sae;

    mfpc.insert(mfpc.end(), {0x80, 0x00});
    none.insert(none.end(), {0x00, 0x00});

    auto a = assoc(mfpc);
    EXPECT_TRUE(iwx_assoc_mfp(a.data(), a.size()));

    auto r = assoc(mfpc, true);
    EXPECT_TRUE(iwx_assoc_mfp(r.data(), r.size()));

    auto n = assoc(none);
    EXPECT_FALSE(iwx_assoc_mfp(n.data(), n.size()));

    // Without the capabilities, or cut short: not asked.
    auto s = assoc(sae);
    EXPECT_FALSE(iwx_assoc_mfp(s.data(), s.size()));
    EXPECT_FALSE(iwx_assoc_mfp(a.data(), a.size() - 1));

    // Not an association request.
    a[0] = 0x10;
    EXPECT_FALSE(iwx_assoc_mfp(a.data(), a.size()));
}

TEST(IwxAggregation, ThePairwiseKeyOfProtectedManagementFramesSaysSo)
{
    const uint8_t tk[16] = {1, 2, 3};
    iwx_command   c;

    iwx_build_key(&c, 1, IWX_STATION_ID, false, 0, tk, true, false);

    iwx_sec_key_cmd k;

    ASSERT_EQ(c.length, sizeof(k));
    memcpy(&k, c.data, sizeof(k));
    EXPECT_EQ(k.u.add.key_flags, uint32_t(IWX_SEC_KEY_FLAG_CIPHER_CCMP | IWX_SEC_KEY_FLAG_MFP));

    // A group key never: the IGTK is the layer's.
    iwx_build_key(&c, 1, IWX_STATION_ID, true, 2, tk, true, false);
    memcpy(&k, c.data, sizeof(k));
    EXPECT_EQ(k.u.add.key_flags, uint32_t(IWX_SEC_KEY_FLAG_CIPHER_CCMP | IWX_SEC_KEY_FLAG_MCAST_KEY));

    // ADD_STA_KEY's flag.
    iwx_build_key(&c, 0, IWX_STATION_ID, false, 0, tk, true, false);

    iwx_add_sta_key_cmd a;

    ASSERT_EQ(c.length, sizeof(a));
    memcpy(&a, c.data, sizeof(a));
    EXPECT_TRUE(a.common.key_flags & IWX_STA_KEY_MFP);
}

/** A TX response of @p frames statuses and the SCD's SSN after them. */
std::vector<uint8_t> tx_resp(uint8_t frames, uint32_t ssn)
{
    std::vector<uint8_t> b(sizeof(iwx_tx_resp) + (frames ? frames - 1 : 0) * sizeof(iwx_agg_tx_status) + 4, 0);

    b[0] = frames;
    memcpy(b.data() + b.size() - 4, &ssn, 4);
    return b;
}

TEST(IwxAggregation, TxResponsesGiveTheirSsnAfterTheStatuses)
{
    unsigned frames;
    uint32_t ssn;

    auto one = tx_resp(1, 77);
    ASSERT_TRUE(iwx_tx_resp_ssn(one.data(), one.size(), &frames, &ssn));
    EXPECT_EQ(frames, 1u);
    EXPECT_EQ(ssn, 77u);

    auto agg = tx_resp(5, 300);
    ASSERT_TRUE(iwx_tx_resp_ssn(agg.data(), agg.size(), &frames, &ssn));
    EXPECT_EQ(frames, 5u);
    EXPECT_EQ(ssn, 300u);

    EXPECT_FALSE(iwx_tx_resp_ssn(agg.data(), agg.size() - 1, &frames, &ssn));
}

/** A BA_NOTIF of station @p sta with the queues of @p tfds, and @p ratids RA-TID entries counted. */
std::vector<uint8_t> ba_notif(uint8_t sta, const std::vector<iwx_compressed_ba_tfd> &tfds, uint16_t ratids = 0)
{
    iwx_compressed_ba_notif n;

    memset(&n, 0, sizeof(n));
    n.flags      = IWX_MVM_BA_RESP_TX_AGG;
    n.sta_id     = sta;
    n.txed       = 12;
    n.done       = 11;
    n.tx_rate    = 0x12345678;
    n.tfd_cnt    = (uint16_t)tfds.size();
    n.ra_tid_cnt = ratids;

    std::vector<uint8_t> b(sizeof(n) + tfds.size() * sizeof(iwx_compressed_ba_tfd) +
                           ratids * sizeof(iwx_compressed_ba_ratid));

    memcpy(b.data(), &n, sizeof(n));

    for(size_t i = 0; i < tfds.size(); i++) memcpy(b.data() + sizeof(n) + i * sizeof(tfds[i]), &tfds[i], 8);

    return b;
}

TEST(IwxAggregation, CompressedBlockAcksTellEachQueuesProgress)
{
    auto         b = ba_notif(IWX_STATION_ID,
                              {
                                  {2, 140, 2, 0, {0, 0}},
                                  {3,   9, 3, 6, {0, 0}}
    },
                              1);
    iwx_ba_notif n;

    ASSERT_TRUE(iwx_parse_compressed_ba(b.data(), b.size(), IWX_STATION_ID, &n));
    EXPECT_EQ(n.flags, uint32_t(IWX_MVM_BA_RESP_TX_AGG));
    EXPECT_EQ(n.txed, 12);
    EXPECT_EQ(n.done, 11);
    EXPECT_EQ(n.rate, 0x12345678u);
    ASSERT_EQ(n.count, 2u);
    EXPECT_EQ(n.tfd[0].queue, 2);
    EXPECT_EQ(n.tfd[0].index, 140);
    EXPECT_EQ(n.tfd[0].tid, 0);
    EXPECT_EQ(n.tfd[1].queue, 3);
    EXPECT_EQ(n.tfd[1].index, 9);
    EXPECT_EQ(n.tfd[1].tid, 6);
}

TEST(IwxAggregation, CompressedBlockAcksOfOthersOrShortAreIgnored)
{
    iwx_ba_notif n;
    auto         other = ba_notif(1, {
                                         {2, 140, 2, 0, {0, 0}}
    });
    EXPECT_FALSE(iwx_parse_compressed_ba(other.data(), other.size(), IWX_STATION_ID, &n));

    auto none = ba_notif(IWX_STATION_ID, {});
    EXPECT_FALSE(iwx_parse_compressed_ba(none.data(), none.size(), IWX_STATION_ID, &n));

    auto cut = ba_notif(IWX_STATION_ID,
                        {
                            {2, 140, 2, 0, {0, 0}}
    },
                        2);
    EXPECT_FALSE(iwx_parse_compressed_ba(cut.data(), cut.size() - 1, IWX_STATION_ID, &n));
}

TEST(IwxAggregation, TheRingAdvancesToTheIndexTold)
{
    unsigned tail = 250, tail_hw = 65530;

    // Ten slots done, across the ring's end and the hardware index's.
    EXPECT_EQ(iwx_ring_advance(&tail, &tail_hw, 4, 12, 256, 65536), 10u);
    EXPECT_EQ(tail, 4u);
    EXPECT_EQ(tail_hw, 4u);

    // The index where the tail is: nothing done.
    EXPECT_EQ(iwx_ring_advance(&tail, &tail_hw, 4, 2, 256, 65536), 0u);

    // Beyond the frames queued, or out of range: nothing moves.
    EXPECT_EQ(iwx_ring_advance(&tail, &tail_hw, 10, 2, 256, 65536), 0u);
    EXPECT_EQ(tail_hw, 4u);
    EXPECT_EQ(iwx_ring_advance(&tail, &tail_hw, 70000, 200, 256, 65536), 0u);
    EXPECT_EQ(tail, 4u);
}

}  // namespace