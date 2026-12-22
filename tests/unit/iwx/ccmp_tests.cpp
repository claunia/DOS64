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
 * @file ccmp_tests.cpp
 * @brief Tests of CCMP in IWX.SYS's firmware (D313): the command the microcode of API 77 takes keys with, SEC_KEY_CMD,
 * and ADD_STA_KEY for one without it, byte for byte as OpenBSD's iwx_mld_set_sta_key_cmd(), iwx_add_sta_key_cmd() and
 * iwx_delete_key() build them, but for the management frame protection flag, which is the layer's (D298); the frames
 * the firmware encrypts, given without the layer's CCMP header; what becomes of a frame received by the RX_MPDU status
 * and the keys the firmware has; the MIC left by the firmware; and the A-MSDU put together again of the subframes the
 * firmware gives, which the 802.11 layer's own parser, net/wifi/data.c, takes apart.
 */

#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <net/wifi.h>

#include "iwx.h"

namespace
{

const uint8_t own[6]   = {0x02, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE};
const uint8_t bssid[6] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};
const uint8_t host[6]  = {0x02, 0x77, 0x88, 0x99, 0xAB, 0xCD};
const uint8_t group[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
const uint8_t tk[16] = {0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F};

std::string hex(const void *data, size_t length)
{
    std::string s;
    char        two[3];

    for(size_t i = 0; i < length; i++)
    {
        std::snprintf(two, sizeof(two), "%02x", static_cast<const uint8_t *>(data)[i]);
        s += two;
    }

    return s;
}

template <typename T>
T as(const iwx_command &c)
{
    T t;

    EXPECT_EQ(c.length, sizeof(T));
    memcpy(&t, c.data, sizeof(T));
    return t;
}

std::vector<uint8_t> read_file(const std::string &name)
{
    std::ifstream in(std::string(IWLWIFI_DIR) + "/" + name, std::ios::binary);

    return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

/**
 * A data frame from the access point to @p to, relayed from @p from: QoS of TID @p tid when @p qos, and when
 * @p protect its CCMP header of packet number @p pn and key ID @p key_id, then @p body.
 */
std::vector<uint8_t> from_ap(const uint8_t *to, const uint8_t *from, bool qos, bool protect, uint64_t pn,
                             unsigned key_id, const std::vector<uint8_t> &body, unsigned tid = 0,
                             unsigned sequence = 0x123)
{
    std::vector<uint8_t> f(qos ? 26 : 24, 0);

    f[0] = qos ? 0x88 : 0x08;
    f[1] = uint8_t(0x02 | (protect ? 0x40 : 0));
    memcpy(&f[4], to, 6);
    memcpy(&f[10], bssid, 6);
    memcpy(&f[16], from, 6);
    f[22] = uint8_t(sequence << 4);
    f[23] = uint8_t(sequence >> 4);

    if(qos) f[24] = uint8_t(tid);

    if(protect)
    {
        const uint8_t ccmp[8] = {
            uint8_t(pn),       uint8_t(pn >> 8), 0, uint8_t(0x20 | key_id << 6), uint8_t(pn >> 16), uint8_t(pn >> 24),
            uint8_t(pn >> 32), uint8_t(pn >> 40)};

        f.insert(f.end(), ccmp, ccmp + 8);
    }

    f.insert(f.end(), body.begin(), body.end());
    return f;
}

/** A data frame of the station to the access point, for @p to, as the layer gives it to a device with its key. */
std::vector<uint8_t> to_ap(const uint8_t *to, bool qos, bool protect, uint64_t pn, unsigned key_id,
                           const std::vector<uint8_t> &body)
{
    std::vector<uint8_t> f = from_ap(bssid, to, qos, protect, pn, key_id, body);

    f[1] = uint8_t(0x01 | (protect ? 0x40 : 0));
    memcpy(&f[4], bssid, 6);
    memcpy(&f[10], own, 6);
    memcpy(&f[16], to, 6);
    return f;
}

/** An IPv4 packet of @p length bytes in all after LLC/SNAP: an MSDU. */
std::vector<uint8_t> ipv4(size_t length, uint8_t fill = 0x5A)
{
    std::vector<uint8_t> m = {0xAA, 0xAA, 0x03, 0x00, 0x00, 0x00, 0x08, 0x00, 0x45, 0x00};

    m.push_back(uint8_t(length >> 8));
    m.push_back(uint8_t(length));
    m.resize(8 + length, fill);
    return m;
}

/** What the firmware told of a frame: its RX_MPDU status and flags. */
iwx_rx_frame received(const std::vector<uint8_t> &f, uint32_t status, uint8_t flags2 = 0, uint8_t amsdu_info = 0)
{
    iwx_rx_frame r = {};

    r.frame      = f.data();
    r.length     = uint32_t(f.size());
    r.status     = status | IWX_RX_MPDU_RES_STATUS_CRC_OK | IWX_RX_MPDU_RES_STATUS_OVERRUN_OK;
    r.mac_flags2 = flags2;
    r.amsdu_info = amsdu_info;
    return r;
}

const uint32_t decrypted =
    IWX_RX_MPDU_RES_STATUS_SEC_CCM_ENC | IWX_RX_MPDU_RES_STATUS_DEC_DONE | IWX_RX_MPDU_RES_STATUS_MIC_OK;

/** The firmware has the pairwise key, of key ID 0, and the group key 1. */
iwx_keys both_keys()
{
    iwx_keys k = {};

    k.pairwise = true;
    k.group[1] = true;
    return k;
}

TEST(IwxCcmp, TheMicrocodeTakesKeysWithSecKeyCmd)
{
    static iwx_firmware fw;

    // iwx_add_sta_key() asks the firmware for SEC_KEY_CMD's version: the AX200's and the AX210's of API 77 have 1.
    for(const char *name : {"iwlwifi-cc-a0-77.ucode", "iwlwifi-ty-a0-gf-a0-77.ucode"})
    {
        std::vector<uint8_t> file = read_file(name);

        ASSERT_FALSE(file.empty()) << name;
        ASSERT_EQ(iwx_parse_firmware(file.data(), file.size(), &fw), IWX_FW_OK) << name;

        int version = iwx_lookup_cmd_ver(&fw, IWX_DATA_PATH_GROUP, IWX_SEC_KEY_CMD);

        EXPECT_EQ(version, 1) << name;
        EXPECT_TRUE(iwx_has_sec_key(version)) << name;
    }

    // A firmware that does not tell of it, or tells version 0, takes ADD_STA_KEY.
    EXPECT_FALSE(iwx_has_sec_key(IWX_FW_CMD_VER_UNKNOWN));
    EXPECT_FALSE(iwx_has_sec_key(0));
}

TEST(IwxCcmp, SecKeyCmdOfThePairwiseKey)
{
    iwx_command c;

    iwx_build_key(&c, 1, IWX_STATION_ID, false, 0, tk, false, false);
    EXPECT_EQ(c.id, iwx_cmd_id(IWX_SEC_KEY_CMD, IWX_DATA_PATH_GROUP, 0));
    EXPECT_EQ(c.id, uint32_t(IWX_WIDE_ID(IWX_DATA_PATH_GROUP, IWX_SEC_KEY_CMD)));

    // iwx_mld_set_sta_key_cmd() of a pairwise key, without the node's MFP: its fields set as it sets them.
    iwx_sec_key_cmd e;

    memset(&e, 0, sizeof(e));
    e.u.add.sta_mask  = 1 << IWX_STATION_ID;
    e.u.add.key_id    = 0;
    e.u.add.key_flags = IWX_SEC_KEY_FLAG_CIPHER_CCMP;
    e.u.add.tx_seq    = 0;
    memcpy(e.u.add.key, tk, sizeof(tk));
    e.action = IWX_FW_CTXT_ACTION_ADD;
    ASSERT_EQ(c.length, sizeof(e));
    EXPECT_EQ(memcmp(c.data, &e, sizeof(e)), 0);

    // Its bytes: action add (1), station mask 1, key ID 0, flags CCMP (2), the key in 32 bytes, the TKIP MIC keys, the
    // receive and transmit sequence counters, 0.
    EXPECT_EQ(hex(c.data, c.length), "01000000"
                                     "01000000"
                                     "00000000"
                                     "02000000"
                                     "101112131415161718191a1b1c1d1e1f"
                                     "00000000000000000000000000000000"
                                     "0000000000000000"
                                     "0000000000000000"
                                     "0000000000000000"
                                     "0000000000000000");

    // The management frame protection flag is never set: the layer protects management frames itself.
    EXPECT_EQ(as<iwx_sec_key_cmd>(c).u.add.key_flags & IWX_SEC_KEY_FLAG_MFP, 0u);
}

TEST(IwxCcmp, SecKeyCmdOfAGroupKeyAndOfAKeyRemoved)
{
    iwx_command c;

    // A group key, of key ID 2: a multicast key.
    iwx_build_key(&c, 1, IWX_STATION_ID, true, 2, tk, false, false);

    iwx_sec_key_cmd k = as<iwx_sec_key_cmd>(c);

    EXPECT_EQ(k.action, uint32_t(IWX_FW_CTXT_ACTION_ADD));
    EXPECT_EQ(k.u.add.sta_mask, 1u);
    EXPECT_EQ(k.u.add.key_id, 2u);
    EXPECT_EQ(k.u.add.key_flags, uint32_t(IWX_SEC_KEY_FLAG_CIPHER_CCMP | IWX_SEC_KEY_FLAG_MCAST_KEY));
    EXPECT_EQ(memcmp(k.u.add.key, tk, 16), 0);

    // Removed, iwx_mld_set_sta_key_cmd() with remove_key: the same fields, which are the remove command's station
    // mask, key ID and key flags, with the action; the layer gives no key then.
    iwx_build_key(&c, 1, IWX_STATION_ID, true, 2, nullptr, false, true);
    k = as<iwx_sec_key_cmd>(c);
    EXPECT_EQ(k.action, uint32_t(IWX_FW_CTXT_ACTION_REMOVE));
    EXPECT_EQ(k.u.remove.sta_mask, 1u);
    EXPECT_EQ(k.u.remove.key_id, 2u);
    EXPECT_EQ(k.u.remove.key_flags, uint32_t(IWX_SEC_KEY_FLAG_CIPHER_CCMP | IWX_SEC_KEY_FLAG_MCAST_KEY));
    EXPECT_EQ(hex(k.u.add.key, 32), std::string(64, '0'));

    iwx_build_key(&c, 1, IWX_STATION_ID, false, 0, nullptr, false, true);
    k = as<iwx_sec_key_cmd>(c);
    EXPECT_EQ(k.action, uint32_t(IWX_FW_CTXT_ACTION_REMOVE));
    EXPECT_EQ(k.u.remove.key_flags, uint32_t(IWX_SEC_KEY_FLAG_CIPHER_CCMP));
}

TEST(IwxCcmp, AddStaKeyWithoutSecKeyCmd)
{
    iwx_command c;

    // iwx_add_sta_key_cmd() of the pairwise key: CCM, the key map, key ID 0, at offset 0 of station 0.
    iwx_build_key(&c, IWX_FW_CMD_VER_UNKNOWN, IWX_STATION_ID, false, 0, tk, false, false);
    EXPECT_EQ(c.id, uint32_t(IWX_ADD_STA_KEY));

    iwx_add_sta_key_cmd e;

    memset(&e, 0, sizeof(e));
    e.common.key_flags  = IWX_STA_KEY_FLG_CCM | IWX_STA_KEY_FLG_WEP_KEY_MAP | (0 << IWX_STA_KEY_FLG_KEYID_POS);
    e.common.key_offset = 0;
    memcpy(e.common.key, tk, sizeof(tk));
    e.common.sta_id    = IWX_STATION_ID;
    e.transmit_seq_cnt = 0;
    ASSERT_EQ(c.length, sizeof(e));
    EXPECT_EQ(memcmp(c.data, &e, sizeof(e)), 0);
    EXPECT_EQ(hex(c.data, 4), "00000a00");
    EXPECT_EQ(c.length, 76u);

    // A group key, of key ID 1: multicast, at offset 1.
    iwx_build_key(&c, 0, IWX_STATION_ID, true, 1, tk, false, false);

    iwx_add_sta_key_cmd k = as<iwx_add_sta_key_cmd>(c);

    EXPECT_EQ(k.common.key_flags, IWX_STA_KEY_FLG_CCM | IWX_STA_KEY_FLG_WEP_KEY_MAP | (1 << IWX_STA_KEY_FLG_KEYID_POS) |
                                      IWX_STA_KEY_MULTICAST);
    EXPECT_EQ(k.common.key_offset, 1);
    EXPECT_EQ(k.common.key_flags & IWX_STA_KEY_MFP, 0);

    // iwx_delete_key(): not valid, no encryption, the key map and the key ID, at the key's offset.
    iwx_build_key(&c, 0, IWX_STATION_ID, true, 1, nullptr, false, true);
    k = as<iwx_add_sta_key_cmd>(c);
    EXPECT_EQ(k.common.key_flags, IWX_STA_KEY_NOT_VALID | IWX_STA_KEY_FLG_NO_ENC | IWX_STA_KEY_FLG_WEP_KEY_MAP |
                                      (1 << IWX_STA_KEY_FLG_KEYID_POS));
    EXPECT_EQ(k.common.key_offset, 1);
    EXPECT_EQ(k.common.sta_id, IWX_STATION_ID);
}

TEST(IwxCcmp, FramesTheFirmwareEncrypts)
{
    iwx_keys             none = {}, keys = both_keys();
    std::vector<uint8_t> f = to_ap(host, true, true, 7, 0, ipv4(40));

    // A protected data frame to the access point, the pairwise key in the firmware: without its CCMP header.
    EXPECT_EQ(iwx_tx_crypto(f.data(), f.size(), &keys), size_t(IWX_CCMP_HEADER));

    // Without the key, the layer encrypted it: as it is.
    EXPECT_EQ(iwx_tx_crypto(f.data(), f.size(), &none), 0u);

    // One for a group goes to the access point too, with the pairwise key.
    f = to_ap(group, false, true, 8, 0, ipv4(40));
    EXPECT_EQ(iwx_tx_crypto(f.data(), f.size(), &keys), size_t(IWX_CCMP_HEADER));

    // In the clear, as the handshake's first frames: as it is.
    f = to_ap(host, true, false, 0, 0, ipv4(40));
    EXPECT_EQ(iwx_tx_crypto(f.data(), f.size(), &keys), 0u);

    // Of another key ID, or without the Extended IV: not the layer's header for that key.
    f = to_ap(host, true, true, 7, 1, ipv4(40));
    EXPECT_EQ(iwx_tx_crypto(f.data(), f.size(), &keys), 0u);
    f = to_ap(host, true, true, 7, 0, ipv4(40));
    f[26 + 3] &= uint8_t(~0x20);
    EXPECT_EQ(iwx_tx_crypto(f.data(), f.size(), &keys), 0u);

    // A protected management frame, a deauthentication the layer encrypted: as it is.
    std::vector<uint8_t> m(24 + 8 + 2 + 8, 0);

    m[0] = 0xC0;
    m[1] = 0x40;
    memcpy(&m[4], bssid, 6);
    m[24 + 3] = 0x20;
    EXPECT_EQ(iwx_tx_crypto(m.data(), m.size(), &keys), 0u);

    // Too short for a CCMP header.
    f = to_ap(host, true, true, 7, 0, {});
    f.resize(26 + 4);
    EXPECT_EQ(iwx_tx_crypto(f.data(), f.size(), &keys), 0u);
}

TEST(IwxCcmp, TheTxCommandOfAFrameToEncrypt)
{
    iwx_keys             keys = both_keys();
    std::vector<uint8_t> f    = to_ap(host, true, true, 7, 0, ipv4(40));
    size_t               skip = iwx_tx_crypto(f.data(), f.size(), &keys);
    uint8_t              cmd[128];

    // iwx_tx(): the frame's length without the CCMP header and the MIC, which the firmware adds, and no
    // IWX_TX_FLAGS_ENCRYPT_DIS; the header, its Protected bit set, in the command, padded to 4 bytes.
    size_t size = iwx_build_tx(cmd, true, f.data(), 26, f.size() - skip, 0, 0, skip != 0);

    iwx_tx_cmd_gen3 t;

    memcpy(&t, cmd, sizeof(t));
    EXPECT_EQ(t.len, 26 + 48);
    EXPECT_EQ(t.flags & IWX_TX_FLAGS_ENCRYPT_DIS, 0);
    EXPECT_EQ(t.flags, 0);
    EXPECT_EQ(t.offload_assist, uint32_t(IWX_TX_CMD_OFFLD_MH_SIZE(13) | IWX_TX_CMD_OFFLD_PAD));
    EXPECT_EQ(memcmp(cmd + size, f.data(), 26), 0);
    EXPECT_EQ(cmd[size + 1] & 0x40, 0x40);

    // The AX200's command.
    size = iwx_build_tx(cmd, false, f.data(), 26, f.size() - skip, 0, 0, true);

    iwx_tx_cmd_gen2 g;

    memcpy(&g, cmd, sizeof(g));
    EXPECT_EQ(g.len, 26 + 48);
    EXPECT_EQ(g.flags, 0u);

    // Without the key in the firmware, as before.
    size = iwx_build_tx(cmd, true, f.data(), 26, f.size(), 0, 0, false);
    memcpy(&t, cmd, sizeof(t));
    EXPECT_EQ(t.len, f.size());
    EXPECT_EQ(t.flags, IWX_TX_FLAGS_ENCRYPT_DIS);
}

/** What becomes of @p f received with @p status, by @p keys. */
int crypto(const std::vector<uint8_t> &f, uint32_t status, const iwx_keys &keys)
{
    iwx_rx_frame r = received(f, status);

    return iwx_rx_crypto(&r, &keys, bssid);
}

TEST(IwxCcmp, FramesReceivedByTheKeysInTheFirmware)
{
    iwx_keys             none = {}, keys = both_keys();
    std::vector<uint8_t> u   = from_ap(own, host, true, true, 9, 0, ipv4(40));
    std::vector<uint8_t> g   = from_ap(group, host, false, true, 9, 1, ipv4(40));
    const uint32_t       ccm = IWX_RX_MPDU_RES_STATUS_SEC_CCM_ENC, done = IWX_RX_MPDU_RES_STATUS_DEC_DONE;

    // iwx_rx_hwdecrypt()'s checks: decrypted by CCM, its MIC right.
    EXPECT_EQ(crypto(u, decrypted, keys), IWX_RX_DECRYPTED);
    EXPECT_EQ(crypto(g, decrypted, keys), IWX_RX_DECRYPTED);

    // Its MIC wrong; not decrypted, or not by CCM: dropped, as the layer takes every frame of that key for decrypted.
    EXPECT_EQ(crypto(u, ccm | done, keys), IWX_RX_BAD_MIC);
    EXPECT_EQ(crypto(u, ccm | IWX_RX_MPDU_RES_STATUS_MIC_OK, keys), IWX_RX_NOT_DECRYPTED);
    EXPECT_EQ(crypto(u, ccm, keys), IWX_RX_NOT_DECRYPTED);
    EXPECT_EQ(crypto(u, IWX_RX_MPDU_RES_STATUS_SEC_ENC_ERR, keys), IWX_RX_NOT_DECRYPTED);
    EXPECT_EQ(crypto(g, IWX_RX_MPDU_RES_STATUS_SEC_NO_ENC, keys), IWX_RX_NOT_DECRYPTED);
    EXPECT_EQ(crypto(u, IWX_RX_MPDU_RES_STATUS_SEC_TKIP_ENC | done | IWX_RX_MPDU_RES_STATUS_MIC_OK, keys),
              IWX_RX_NOT_DECRYPTED);

    // Without keys in the firmware, every frame as it came, for the layer's CCMP: as before D313.
    EXPECT_EQ(crypto(u, ccm, none), IWX_RX_AS_IS);
    EXPECT_EQ(crypto(g, IWX_RX_MPDU_RES_STATUS_SEC_ENC_ERR, none), IWX_RX_AS_IS);
    EXPECT_EQ(crypto(u, 0, none), IWX_RX_AS_IS);

    // A key the firmware refused is the layer's: the group key 2 here, and the pairwise key there.
    std::vector<uint8_t> g2 = from_ap(group, host, false, true, 9, 2, ipv4(40));

    EXPECT_EQ(crypto(g2, ccm, keys), IWX_RX_AS_IS);

    iwx_keys group_only = {};

    group_only.group[1] = true;
    EXPECT_EQ(crypto(u, ccm, group_only), IWX_RX_AS_IS);
    EXPECT_EQ(crypto(g, decrypted, group_only), IWX_RX_DECRYPTED);

    // Decrypted with a key the layer does not know the firmware has: the layer would decrypt it again.
    EXPECT_EQ(crypto(g2, decrypted, keys), IWX_RX_UNEXPECTED);
    EXPECT_EQ(crypto(u, decrypted, none), IWX_RX_UNEXPECTED);

    // A frame to the station of another key ID than the pairwise key's: a group key must not pass for it.
    std::vector<uint8_t> u1 = from_ap(own, host, true, true, 9, 1, ipv4(40));

    EXPECT_EQ(crypto(u1, decrypted, keys), IWX_RX_OTHER_KEY);
    EXPECT_EQ(crypto(u1, ccm, keys), IWX_RX_OTHER_KEY);

    // Frames in the clear, EAPOL's before the keys: as they came.
    std::vector<uint8_t> clear = from_ap(own, host, true, false, 0, 0, ipv4(40));

    EXPECT_EQ(crypto(clear, 0, keys), IWX_RX_AS_IS);

    // Another network's protected frames, which the filter may let through.
    std::vector<uint8_t> other = u;

    other[10] ^= 0x10;
    EXPECT_EQ(crypto(other, ccm, keys), IWX_RX_AS_IS);
    EXPECT_EQ(crypto(other, decrypted, keys), IWX_RX_UNEXPECTED);

    // Without the Extended IV, or too short for a CCMP header: the layer's to drop.
    std::vector<uint8_t> bad = u;

    bad[26 + 3] &= uint8_t(~0x20);
    EXPECT_EQ(crypto(bad, ccm, keys), IWX_RX_AS_IS);
    bad = u;
    bad.resize(26 + 4);
    EXPECT_EQ(crypto(bad, ccm, keys), IWX_RX_AS_IS);
}

TEST(IwxCcmp, ManagementFramesOfThePairwiseKey)
{
    iwx_keys             keys = both_keys(), none = {};
    std::vector<uint8_t> m(24 + 8 + 2 + 8, 0);

    // A protected deauthentication of the access point, of the pairwise key the firmware has: decrypted, its MIC right,
    // it is handed on for DOS64_WIFI_DEVICE_MGMT_DECRYPT (D342); one the firmware did not decrypt, or of a wrong MIC,
    // is dropped, the layer taking what it is handed for decrypted.
    m[0] = 0xC0;
    m[1] = 0x40;
    memcpy(&m[4], own, 6);
    memcpy(&m[10], bssid, 6);
    memcpy(&m[16], bssid, 6);
    m[24 + 3] = 0x20;
    EXPECT_EQ(crypto(m, decrypted, keys), IWX_RX_MGMT_DECRYPTED);
    EXPECT_EQ(crypto(m, IWX_RX_MPDU_RES_STATUS_SEC_CCM_ENC, keys), IWX_RX_NOT_DECRYPTED);
    EXPECT_EQ(crypto(m, IWX_RX_MPDU_RES_STATUS_SEC_NO_ENC, keys), IWX_RX_NOT_DECRYPTED);
    EXPECT_EQ(crypto(m, decrypted & ~uint32_t(IWX_RX_MPDU_RES_STATUS_MIC_OK), keys), IWX_RX_BAD_MIC);

    // Without the pairwise key in the firmware, as with /SOFTCCMP: as it came, for the layer's CCMP (D298).
    EXPECT_EQ(crypto(m, IWX_RX_MPDU_RES_STATUS_SEC_CCM_ENC, none), IWX_RX_AS_IS);
    EXPECT_EQ(crypto(m, decrypted, none), IWX_RX_UNEXPECTED);

    // A beacon, and an unprotected action frame.
    m[0] = 0x80;
    m[1] = 0;
    EXPECT_EQ(crypto(m, 0, keys), IWX_RX_AS_IS);
}

TEST(IwxCcmp, TheMicTheFirmwareLeavesAfterAManagementFrame)
{
    // The AX210's ADDBA request of 52 bytes, decrypted: its descriptor's flags 40 tell 8 bytes of MIC after it.
    std::vector<uint8_t> m(52, 0);
    iwx_rx_frame         f = received(m, decrypted);

    f.mac_flags1 = 0x40;
    EXPECT_EQ(iwx_mgmt_mic_left(&f), 8u);

    // A data frame's flags, 02: none.
    f.mac_flags1 = 0x02;
    EXPECT_EQ(iwx_mgmt_mic_left(&f), 0u);

    // Too short to hold a MIC after its CCMP header.
    f.mac_flags1 = 0x40;
    f.length     = 24 + 8 + 4;
    EXPECT_EQ(iwx_mgmt_mic_left(&f), 0u);
}

TEST(IwxCcmp, TheStatusAndFlagsOfTheDescriptor)
{
    // iwx_rx_mpdu_mq(): a decrypted subframe of an A-MSDU, its header padded after the CCMP header.
    std::vector<uint8_t> f = from_ap(own, host, true, true, 9, 0, ipv4(40));
    iwx_rx_mpdu_desc     d;

    memset(&d, 0, sizeof(d));
    d.mpdu_len   = uint16_t(f.size() + 2);
    d.mac_flags1 = 0x40;
    d.mac_flags2 = IWX_RX_MPDU_MFLG2_PAD | IWX_RX_MPDU_MFLG2_AMSDU;
    d.amsdu_info = IWX_RX_MPDU_AMSDU_LAST_SUBFRAME | 1;
    d.status     = decrypted | IWX_RX_MPDU_RES_STATUS_CRC_OK | IWX_RX_MPDU_RES_STATUS_OVERRUN_OK;

    std::vector<uint8_t> v(sizeof(d) + f.size() + 2);

    memcpy(v.data(), &d, sizeof(d));
    memcpy(v.data() + sizeof(d), f.data(), 34);
    memcpy(v.data() + sizeof(d) + 36, f.data() + 34, f.size() - 34);

    iwx_rx_frame r;

    ASSERT_TRUE(iwx_parse_mpdu(v.data(), v.size(), true, &r));
    ASSERT_EQ(r.length, f.size());
    EXPECT_EQ(memcmp(r.frame, f.data(), f.size()), 0);
    EXPECT_EQ(r.mac_flags1, 0x40);
    EXPECT_EQ((r.mac_flags1 & IWX_RX_MPDU_MFLG1_MIC_CRC_LEN_MASK) >> IWX_RX_MPDU_MFLG1_MIC_CRC_LEN_SHIFT, 8);
    EXPECT_EQ(r.mac_flags2 & IWX_RX_MPDU_MFLG2_AMSDU, IWX_RX_MPDU_MFLG2_AMSDU);
    EXPECT_EQ(r.amsdu_info & IWX_RX_MPDU_AMSDU_SUBFRAME_IDX_MASK, 1);
    EXPECT_EQ(r.amsdu_info & IWX_RX_MPDU_AMSDU_LAST_SUBFRAME, IWX_RX_MPDU_AMSDU_LAST_SUBFRAME);

    iwx_keys keys = both_keys();

    EXPECT_EQ(iwx_rx_crypto(&r, &keys, bssid), IWX_RX_DECRYPTED);
}

TEST(IwxCcmp, TheLengthAnMsduTells)
{
    std::vector<uint8_t> ip = ipv4(84);

    EXPECT_EQ(iwx_msdu_length(ip.data(), ip.size()), 92u);
    EXPECT_EQ(iwx_msdu_length(ip.data(), ip.size() + 8), 92u);

    // IPv6: 40 bytes and its payload's length; ARP: 28 bytes; EAPOL: 4 bytes and its body's length.
    std::vector<uint8_t> ip6 = {0xAA, 0xAA, 0x03, 0, 0, 0, 0x86, 0xDD, 0x60, 0, 0, 0, 0x00, 0x20};

    ip6.resize(8 + 40 + 32, 0);
    EXPECT_EQ(iwx_msdu_length(ip6.data(), ip6.size()), 80u);

    std::vector<uint8_t> arp = {0xAA, 0xAA, 0x03, 0, 0, 0, 0x08, 0x06, 0, 1, 8, 0, 6, 4, 0, 1};

    arp.resize(8 + 28, 0);
    EXPECT_EQ(iwx_msdu_length(arp.data(), arp.size()), 36u);

    std::vector<uint8_t> eapol = {0xAA, 0xAA, 0x03, 0, 0, 0, 0x88, 0x8E, 2, 3, 0x00, 0x5F};

    eapol.resize(8 + 4 + 95, 0);
    EXPECT_EQ(iwx_msdu_length(eapol.data(), eapol.size()), 107u);

    // Another protocol, another LLC, a wrong IP version or a header cut short: not told.
    std::vector<uint8_t> other = {0xAA, 0xAA, 0x03, 0, 0, 0, 0x88, 0xCC, 1, 2, 3, 4};

    EXPECT_EQ(iwx_msdu_length(other.data(), other.size()), 0u);
    ip[0] = 0x42;
    EXPECT_EQ(iwx_msdu_length(ip.data(), ip.size()), 0u);
    ip    = ipv4(84);
    ip[8] = 0x65;
    EXPECT_EQ(iwx_msdu_length(ip.data(), ip.size()), 0u);
    ip = ipv4(84);
    EXPECT_EQ(iwx_msdu_length(ip.data(), 20), 0u);
    EXPECT_EQ(iwx_msdu_length(ip.data(), 4), 0u);
}

TEST(IwxCcmp, TheMicTheFirmwareLeaves)
{
    std::vector<uint8_t> ip = ipv4(84);

    // The firmware took the MIC off: nothing after the packet.
    EXPECT_EQ(iwx_mic_left(ip.data(), ip.size()), 0u);

    // It left it: exactly 8 bytes after what the packet says it is.
    ip.resize(ip.size() + 8, 0xEE);
    EXPECT_EQ(iwx_mic_left(ip.data(), ip.size()), size_t(IWX_CCMP_MIC));

    // Any other difference is not a MIC: a frame is never cut short of its own data.
    ip.resize(ip.size() + 1, 0xEE);
    EXPECT_EQ(iwx_mic_left(ip.data(), ip.size()), 0u);
    ip.resize(8 + 84 + 4);
    EXPECT_EQ(iwx_mic_left(ip.data(), ip.size()), 0u);
    ip.resize(8 + 60);
    EXPECT_EQ(iwx_mic_left(ip.data(), ip.size()), 0u);

    // A protocol that does not tell its length: nothing is taken off.
    std::vector<uint8_t> other = {0xAA, 0xAA, 0x03, 0, 0, 0, 0x88, 0xCC, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};

    EXPECT_EQ(iwx_mic_left(other.data(), other.size()), 0u);
}

TEST(IwxCcmp, AnAmsduIsPutTogetherAgain)
{
    // Three subframes the firmware took out of an A-MSDU: the same header and packet number before each MSDU, as
    // iwx_rx_mpdu_mq() tells, the second with its MIC left.
    std::vector<uint8_t> m1 = ipv4(61, 0x11), m2 = ipv4(40, 0x22), m3 = ipv4(100, 0x33);
    std::vector<uint8_t> f1 = from_ap(own, host, true, true, 0x0000A1B2C3D4, 0, m1, 5);
    std::vector<uint8_t> f2 = from_ap(own, bssid, true, true, 0x0000A1B2C3D4, 0, m2, 5);
    std::vector<uint8_t> f3 = from_ap(own, host, true, true, 0x0000A1B2C3D4, 0, m3, 5);

    f1[24] |= 0x80;
    f2.resize(f2.size() + 8, 0xEE);

    static iwx_amsdu a;

    memset(&a, 0, sizeof(a));
    EXPECT_FALSE(iwx_amsdu_continues(&a, f1.data(), f1.size()));
    ASSERT_TRUE(iwx_amsdu_add(&a, f1.data(), f1.size(), 0));
    EXPECT_EQ(a.subframes, 1u);
    EXPECT_EQ(a.body, 34u);
    EXPECT_EQ(a.length, 34u + 14 + 69);

    ASSERT_TRUE(iwx_amsdu_continues(&a, f2.data(), f2.size()));
    ASSERT_TRUE(iwx_amsdu_add(&a, f2.data(), f2.size(), iwx_mic_left(f2.data() + 34, f2.size() - 34)));
    ASSERT_TRUE(iwx_amsdu_continues(&a, f3.data(), f3.size()));
    ASSERT_TRUE(iwx_amsdu_add(&a, f3.data(), f3.size(), 0));
    EXPECT_EQ(a.subframes, 3u);

    // The first subframe, 14 + 69 bytes, is padded to 84, the second, 14 + 48, to 64; the last is not.
    EXPECT_EQ(a.length, 34u + 84 + 64 + 14 + 108);

    // The 802.11 layer reads it as the A-MSDU it is: a protected QoS data frame of TID 5 from the access point, with
    // the packet number once, and its three MSDUs with their destinations and sources.
    wifi_data d;

    ASSERT_TRUE(wifi_parse_data(a.frame, a.length, &d));
    EXPECT_TRUE(d.amsdu);
    EXPECT_TRUE(d.qos);
    EXPECT_TRUE(d.protected_frame);
    EXPECT_TRUE(d.from_ds);
    EXPECT_FALSE(d.to_ds);
    EXPECT_EQ(d.tid, 5);
    EXPECT_EQ(d.header, 26u);
    EXPECT_EQ(memcmp(d.a1, own, 6), 0);
    EXPECT_EQ(memcmp(d.a2, bssid, 6), 0);
    EXPECT_EQ(memcmp(d.a3, bssid, 6), 0);

    // The CCMP header as it came: the packet number 0000A1B2C3D4 and the Extended IV of key ID 0.
    EXPECT_EQ(hex(a.frame + d.header, 8), "d4c30020b2a10000");

    const uint8_t              *da, *sa, *msdu;
    size_t                      at          = 0, n;
    const std::vector<uint8_t> *expected[3] = {&m1, &m2, &m3};
    const uint8_t              *sources[3]  = {host, bssid, host};
    unsigned                    count       = 0;

    while(wifi_amsdu_next(a.frame + 34, a.length - 34, &at, &da, &sa, &msdu, &n))
    {
        ASSERT_LT(count, 3u);
        EXPECT_EQ(memcmp(da, own, 6), 0);
        EXPECT_EQ(memcmp(sa, sources[count], 6), 0);
        ASSERT_EQ(n, expected[count]->size());
        EXPECT_EQ(memcmp(msdu, expected[count]->data(), n), 0);
        count++;
    }

    EXPECT_EQ(count, 3u);
    EXPECT_GE(at, a.length - 34);
}

TEST(IwxCcmp, SubframesLeftWithTheirHeader)
{
    // iwx takes what follows the headers of a subframe the firmware took out for the MSDU. Should the firmware leave
    // the A-MSDU's subframe header before it, where the LLC/SNAP header is tells, and the subframe is kept as it is.
    std::vector<uint8_t> m = ipv4(61, 0x44), whole;

    whole.insert(whole.end(), own, own + 6);
    whole.insert(whole.end(), host, host + 6);
    whole.push_back(uint8_t(m.size() >> 8));
    whole.push_back(uint8_t(m.size()));
    whole.insert(whole.end(), m.begin(), m.end());

    EXPECT_EQ(iwx_subframe_shape(m.data(), m.size()), IWX_SUBFRAME_MSDU);
    EXPECT_EQ(iwx_subframe_shape(whole.data(), whole.size()), IWX_SUBFRAME_WHOLE);

    // With the padding of a subframe that is not the last.
    whole.resize(whole.size() + 3, 0);
    EXPECT_EQ(iwx_subframe_shape(whole.data(), whole.size()), IWX_SUBFRAME_WHOLE);

    // A length past the end, or no LLC/SNAP header at either place.
    std::vector<uint8_t> bad = whole;

    bad[12] = 0x10;
    EXPECT_EQ(iwx_subframe_shape(bad.data(), bad.size()), IWX_SUBFRAME_UNKNOWN);
    bad = std::vector<uint8_t>(60, 0x77);
    EXPECT_EQ(iwx_subframe_shape(bad.data(), bad.size()), IWX_SUBFRAME_UNKNOWN);
    EXPECT_EQ(iwx_subframe_shape(m.data(), 4), IWX_SUBFRAME_UNKNOWN);

    // 802.1H's bridge tunnel is an MSDU's too.
    m[5] = 0xF8;
    EXPECT_EQ(iwx_subframe_shape(m.data(), m.size()), IWX_SUBFRAME_MSDU);
    m[5] = 0;

    // Put together, the subframe keeps its own destination, source and length; the layer reads the same MSDU.
    std::vector<uint8_t> f1 = from_ap(own, bssid, true, true, 77, 0, whole, 3);
    std::vector<uint8_t> f2 = from_ap(own, bssid, true, true, 77, 0, ipv4(40, 0x55), 3);

    static iwx_amsdu a;

    memset(&a, 0, sizeof(a));
    ASSERT_TRUE(iwx_amsdu_add(&a, f1.data(), f1.size(), 0));
    ASSERT_TRUE(iwx_amsdu_add(&a, f2.data(), f2.size(), 0));
    EXPECT_EQ(a.subframes, 2u);
    EXPECT_EQ(a.whole, 1u);

    const uint8_t *da, *sa, *msdu;
    size_t         at = 0, n;

    ASSERT_TRUE(wifi_amsdu_next(a.frame + 34, a.length - 34, &at, &da, &sa, &msdu, &n));
    EXPECT_EQ(memcmp(da, own, 6), 0);
    EXPECT_EQ(memcmp(sa, host, 6), 0);
    ASSERT_EQ(n, m.size());
    EXPECT_EQ(memcmp(msdu, m.data(), n), 0);
    ASSERT_TRUE(wifi_amsdu_next(a.frame + 34, a.length - 34, &at, &da, &sa, &msdu, &n));
    EXPECT_EQ(memcmp(sa, bssid, 6), 0);
    EXPECT_EQ(n, 48u);
    EXPECT_FALSE(wifi_amsdu_next(a.frame + 34, a.length - 34, &at, &da, &sa, &msdu, &n));
}

TEST(IwxCcmp, WhatIsNotOfTheAmsdu)
{
    std::vector<uint8_t> f1 = from_ap(own, host, true, true, 100, 0, ipv4(40), 0);

    static iwx_amsdu a;

    memset(&a, 0, sizeof(a));
    ASSERT_TRUE(iwx_amsdu_add(&a, f1.data(), f1.size(), 0));

    // Another packet number, sequence number, TID, key ID or sender is another frame's.
    EXPECT_TRUE(iwx_amsdu_continues(&a, f1.data(), f1.size()));
    EXPECT_FALSE(iwx_amsdu_continues(&a, from_ap(own, host, true, true, 101, 0, ipv4(40)).data(), f1.size()));
    EXPECT_FALSE(iwx_amsdu_continues(&a, from_ap(own, host, true, true, 100, 0, ipv4(40), 0, 0x124).data(), f1.size()));
    EXPECT_FALSE(iwx_amsdu_continues(&a, from_ap(own, host, true, true, 100, 0, ipv4(40), 1).data(), f1.size()));
    EXPECT_FALSE(iwx_amsdu_continues(&a, from_ap(own, host, true, true, 100, 1, ipv4(40)).data(), f1.size()));

    std::vector<uint8_t> other = f1;

    other[10] ^= 1;
    EXPECT_FALSE(iwx_amsdu_continues(&a, other.data(), other.size()));

    // What is no protected QoS data frame of three addresses is not put in one, and changes nothing.
    size_t               length = a.length;
    std::vector<uint8_t> plain  = from_ap(own, host, true, false, 0, 0, ipv4(40));
    std::vector<uint8_t> legacy = from_ap(own, host, false, true, 100, 0, ipv4(40));

    EXPECT_FALSE(iwx_amsdu_add(&a, plain.data(), plain.size(), 0));
    EXPECT_FALSE(iwx_amsdu_add(&a, legacy.data(), legacy.size(), 0));
    EXPECT_FALSE(iwx_amsdu_add(&a, f1.data(), 30, 0));
    EXPECT_FALSE(iwx_amsdu_add(&a, f1.data(), f1.size(), f1.size()));
    EXPECT_EQ(a.length, length);
    EXPECT_EQ(a.subframes, 1u);

    // Nor one that has no room left: the layer takes frames of IWX_AMSDU_ROOM bytes at most.
    std::vector<uint8_t> big = from_ap(own, host, true, true, 100, 0, ipv4(1500));

    ASSERT_TRUE(iwx_amsdu_add(&a, big.data(), big.size(), 0));
    ASSERT_TRUE(iwx_amsdu_add(&a, big.data(), big.size(), 0));
    length = a.length;
    EXPECT_LE(length, size_t(IWX_AMSDU_ROOM));
    EXPECT_FALSE(iwx_amsdu_add(&a, big.data(), big.size(), 0));
    EXPECT_EQ(a.length, length);
    EXPECT_EQ(a.subframes, 3u);

    // An empty one continues nothing, and starts with any subframe.
    a.length = 0;
    EXPECT_FALSE(iwx_amsdu_continues(&a, f1.data(), f1.size()));
    ASSERT_TRUE(iwx_amsdu_add(&a, big.data(), big.size(), 0));
    EXPECT_EQ(a.subframes, 1u);
}

}  // namespace