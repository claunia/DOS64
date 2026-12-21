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
 * @file cam_tests.cpp
 * @brief Tests of RTL8XXXU.SYS's keys: the CAM's register writes of a pairwise and a group key, as rtwn_set_key() and
 * rtwn_delete_key() make them, the descriptor of a frame the chip encrypts, and the frames received it decrypted.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "rtl8xxxu.h"

namespace
{

const uint8_t router[6] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55};

/** The key 00 01 02 ... 0F. */
struct Key
{
    uint8_t bytes[16];

    Key()
    {
        for(int i = 0; i < 16; i++) bytes[i] = uint8_t(i);
    }
};

/** CAMWRITE's data, then CAMCMD's command of writing it to @p address, polling. */
void expect_write(const rtl8xxxu_reg_write *w, uint32_t address, uint32_t data)
{
    EXPECT_EQ(w[0].address, 0x674);
    EXPECT_EQ(w[0].value, data) << "CAM address " << address;
    EXPECT_EQ(w[1].address, 0x670);
    EXPECT_EQ(w[1].value, 0x80010000u | address);
}

TEST(Rtl8xxxuCam, PairwiseKey)
{
    Key                key;
    rtl8xxxu_reg_write w[RTL8XXXU_CAM_WRITES];

    // Entry 4, CAM addresses 0x20 to 0x27: the key's words at 0x22 to 0x25 first, little-endian; CTL1, the address's
    // last four bytes; CTL0 last, valid (0x8000), AES (4 << 2), key ID 0, the address's first two bytes in its top
    // half.
    ASSERT_EQ(rtl8xxxu_cam_set(false, 0, router, key.bytes, w), 4u);
    expect_write(w + 0, 0x22, 0x03020100);
    expect_write(w + 2, 0x23, 0x07060504);
    expect_write(w + 4, 0x24, 0x0B0A0908);
    expect_write(w + 6, 0x25, 0x0F0E0D0C);
    expect_write(w + 8, 0x21, 0x55443322);
    expect_write(w + 10, 0x20, 0x11008010);
}

TEST(Rtl8xxxuCam, GroupKey)
{
    Key                key;
    rtl8xxxu_reg_write w[RTL8XXXU_CAM_WRITES];

    // Entry 2 for key ID 2, CAM addresses 0x10 to 0x17, with an address of zeros as rtwn gives a group key.
    ASSERT_EQ(rtl8xxxu_cam_set(true, 2, router, key.bytes, w), 2u);
    expect_write(w + 0, 0x12, 0x03020100);
    expect_write(w + 2, 0x13, 0x07060504);
    expect_write(w + 4, 0x14, 0x0B0A0908);
    expect_write(w + 6, 0x15, 0x0F0E0D0C);
    expect_write(w + 8, 0x11, 0x00000000);
    expect_write(w + 10, 0x10, 0x00008012);
    EXPECT_EQ(rtl8xxxu_cam_entry(true, 1), 1u);
    EXPECT_EQ(rtl8xxxu_cam_entry(false, 0), unsigned(RTL8XXXU_CAM_PAIRWISE));
}

TEST(Rtl8xxxuCam, KeyTakenOut)
{
    rtl8xxxu_reg_write w[RTL8XXXU_CAM_WRITES];

    // CTL0 first, which makes the entry invalid, then CTL1 and the key, all zeros.
    ASSERT_EQ(rtl8xxxu_cam_clear(false, 0, w), 4u);
    expect_write(w + 0, 0x20, 0);
    expect_write(w + 2, 0x21, 0);

    for(unsigned i = 0; i < 4; i++) expect_write(w + 4 + 2 * i, 0x22 + i, 0);

    ASSERT_EQ(rtl8xxxu_cam_clear(true, 1, w), 1u);
    expect_write(w + 0, 0x08, 0);
}

uint32_t le32(const uint8_t *p)
{ return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

/** A protected data frame to @p to, To DS or From DS, with a CCMP header of key ID @p id and @p body bytes after it. */
std::vector<uint8_t> protected_data(const uint8_t *to, unsigned id, size_t body, bool ext_iv = true)
{
    std::vector<uint8_t> f(24 + 8 + body + 8, 0);

    f[0] = 0x08;
    f[1] = 0x42;  // From DS, protected.
    std::memcpy(f.data() + 4, to, 6);
    f[24] = 1;
    f[27] = uint8_t(id << 6 | (ext_iv ? 0x20 : 0));
    return f;
}

TEST(Rtl8xxxuCam, DescriptorOfAFrameTheChipEncrypts)
{
    std::vector<uint8_t> f(24 + 8 + 20, 0);
    uint8_t              d[RTL8XXXU_TX_DESCRIPTOR];

    f[0]  = 0x08;
    f[1]  = 0x41;
    f[4]  = 0x02;
    f[22] = 0x90;
    rtl8xxxu_tx_data_descriptor(d, f.data(), f.size(), unsigned(rtl8xxxu_tx_rate(48)), RTL8XXXU_CHIP_88C);
    rtl8xxxu_tx_encrypt(d);

    // The frame's length with its CCMP header and without the MIC the chip adds; TXDW1's CIPHER, AES (3 << 22), with
    // the MAC ID 0, the best effort queue and 802.11b and g's rates; the rest as before, and the checksum again.
    EXPECT_EQ(le32(d + 0), 0x8C200034u);
    EXPECT_EQ(le32(d + 4), 0x00C40040u);

    uint16_t sum = 0;

    for(int i = 0; i < 16; i++) sum ^= uint16_t(d[2 * i] | d[2 * i + 1] << 8);

    EXPECT_EQ(sum, 0);

    // Twice is the same.
    uint8_t again[RTL8XXXU_TX_DESCRIPTOR];

    std::memcpy(again, d, sizeof(d));
    rtl8xxxu_tx_encrypt(again);
    EXPECT_EQ(std::memcmp(again, d, sizeof(d)), 0);
}

TEST(Rtl8xxxuCam, FramesTheChipDecrypted)
{
    const uint8_t station[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
    const uint8_t group[6]   = {0x01, 0x00, 0x5E, 0x00, 0x00, 0x01};

    auto unicast   = protected_data(station, 0, 20);
    auto broadcast = protected_data(group, 1, 20);

    // No key in the CAM: everything as it came, for the layer.
    EXPECT_EQ(rtl8xxxu_rx_security(unicast.data(), uint32_t(unicast.size()), -1, 0), unsigned(RTL8XXXU_RX_AS_IS));
    EXPECT_EQ(rtl8xxxu_rx_security(broadcast.data(), uint32_t(broadcast.size()), -1, 0), unsigned(RTL8XXXU_RX_AS_IS));

    // The pairwise key 0 and group key 1: both decrypted by the chip.
    EXPECT_EQ(rtl8xxxu_rx_security(unicast.data(), uint32_t(unicast.size()), 0, 0x02), unsigned(RTL8XXXU_RX_DECRYPTED));
    EXPECT_EQ(rtl8xxxu_rx_security(broadcast.data(), uint32_t(broadcast.size()), 0, 0x02),
              unsigned(RTL8XXXU_RX_DECRYPTED));

    // A group key the CAM does not have: for the layer.
    auto other = protected_data(group, 2, 20);

    EXPECT_EQ(rtl8xxxu_rx_security(other.data(), uint32_t(other.size()), 0, 0x02), unsigned(RTL8XXXU_RX_AS_IS));

    // A unicast frame of another key ID, or without the Extended IV: dropped, as no group key passes for the pairwise.
    auto wrong_id = protected_data(station, 1, 20);
    auto no_ext   = protected_data(station, 0, 20, false);

    EXPECT_EQ(rtl8xxxu_rx_security(wrong_id.data(), uint32_t(wrong_id.size()), 0, 0x02), unsigned(RTL8XXXU_RX_DROP));
    EXPECT_EQ(rtl8xxxu_rx_security(no_ext.data(), uint32_t(no_ext.size()), 0, 0x02), unsigned(RTL8XXXU_RX_DROP));

    // QoS data: the CCMP header after the QoS Control field.
    std::vector<uint8_t> qos(24 + 2 + 8 + 20 + 8, 0);

    qos[0] = 0x88;
    qos[1] = 0x42;
    std::memcpy(qos.data() + 4, station, 6);
    qos[26 + 3] = 0x20;
    EXPECT_EQ(rtl8xxxu_rx_security(qos.data(), uint32_t(qos.size()), 0, 0), unsigned(RTL8XXXU_RX_DECRYPTED));

    // Management frames, protected or not, and frames in the clear go as they came.
    auto action = protected_data(station, 0, 20);

    action[0] = 0xD0;
    EXPECT_EQ(rtl8xxxu_rx_security(action.data(), uint32_t(action.size()), 0, 0x02), unsigned(RTL8XXXU_RX_AS_IS));
    unicast[1] = 0x02;
    EXPECT_EQ(rtl8xxxu_rx_security(unicast.data(), uint32_t(unicast.size()), 0, 0x02), unsigned(RTL8XXXU_RX_AS_IS));
}

}  // namespace