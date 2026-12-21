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
 * @file sec_tests.cpp
 * @brief Tests of RTW88.SYS's keys: the security engine's CAM writes of a pairwise and a group key, as
 * rtw_sec_write_cam() and rtw_sec_clear_cam() make them, the entries rtw_ops_set_key() chooses, RTW_SEC_CONFIG, the
 * descriptor of a frame the chip encrypts, and what becomes of the frames received by their descriptor's flags.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "rtw88.h"

namespace
{

const uint8_t router[6]  = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55};
const uint8_t station[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
const uint8_t all[6]     = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

/** The key 00 01 02 ... 0F. */
struct Key
{
    uint8_t bytes[16];

    Key()
    {
        for(int i = 0; i < 16; i++) bytes[i] = uint8_t(i);
    }
};

/** The content in RTW_SEC_WRITE_REG, then the command of writing it to CAM address @p address, polling. */
void expect_write(const rtw88_reg_write *w, uint32_t address, uint32_t content)
{
    EXPECT_EQ(w[0].address, 0x674);
    EXPECT_EQ(w[0].value, content) << "CAM address " << address;
    EXPECT_EQ(w[1].address, 0x670);
    EXPECT_EQ(w[1].value, 0x80010000u | address);
}

TEST(Rtw88Sec, PairwiseKey)
{
    Key             key;
    rtw88_reg_write w[RTW88_SEC_CAM_WRITES];

    // Entry 4, CAM addresses 0x20 to 0x27, from the last word to the first: two of zeros, the key's four, the
    // address's last four bytes, then the key ID 0, AES (4 << 2), not a group's, valid (bit 15), and the address's
    // first two bytes.
    ASSERT_EQ(rtw88_sec_cam_write(4, false, 0, router, key.bytes, w), unsigned(RTW88_SEC_CAM_WRITES));
    expect_write(w + 0, 0x27, 0);
    expect_write(w + 2, 0x26, 0);
    expect_write(w + 4, 0x25, 0x0F0E0D0C);
    expect_write(w + 6, 0x24, 0x0B0A0908);
    expect_write(w + 8, 0x23, 0x07060504);
    expect_write(w + 10, 0x22, 0x03020100);
    expect_write(w + 12, 0x21, 0x55443322);
    expect_write(w + 14, 0x20, 0x11008010);
}

TEST(Rtw88Sec, GroupKey)
{
    Key             key;
    rtw88_reg_write w[RTW88_SEC_CAM_WRITES];

    // Entry 1 for key ID 1, CAM addresses 8 to 15, the broadcast address and the group bit (bit 6).
    ASSERT_EQ(rtw88_sec_cam_write(1, true, 1, all, key.bytes, w), unsigned(RTW88_SEC_CAM_WRITES));
    expect_write(w + 0, 0x0F, 0);
    expect_write(w + 4, 0x0D, 0x0F0E0D0C);
    expect_write(w + 10, 0x0A, 0x03020100);
    expect_write(w + 12, 0x09, 0xFFFFFFFF);
    expect_write(w + 14, 0x08, 0xFFFF8051);
}

TEST(Rtw88Sec, KeyTakenOut)
{
    rtw88_reg_write w[2];

    // The first word, 0: the entry invalid.
    ASSERT_EQ(rtw88_sec_cam_clear(4, w), 2u);
    expect_write(w, 0x20, 0);
}

TEST(Rtw88Sec, Entries)
{
    // Group keys by their key ID; the pairwise key in the first free entry from 4, or the one it has.
    EXPECT_EQ(rtw88_sec_cam_entry(true, 2, -1, 0), 2);
    EXPECT_EQ(rtw88_sec_cam_entry(false, 0, -1, 0x06), 4);
    EXPECT_EQ(rtw88_sec_cam_entry(false, 0, -1, 0x16), 5);
    EXPECT_EQ(rtw88_sec_cam_entry(false, 0, 4, 0x16), 4);
    EXPECT_EQ(rtw88_sec_cam_entry(false, 0, -1, 0xFFFFFFFF), -1);
    EXPECT_EQ(rtw88_sec_cam_entry(true, 4, -1, 0), -1);
}

TEST(Rtw88Sec, EngineConfiguration)
{
    // Encryption and decryption, the default keys for unicast and group frames both ways; the rest kept.
    EXPECT_EQ(rtw88_sec_config(0), 0x00CF);
    EXPECT_EQ(rtw88_sec_config(0x0100), 0x01CF);
}

uint32_t le32(const uint8_t *p)
{ return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

TEST(Rtw88Sec, DescriptorOfAFrameTheChipEncrypts)
{
    std::vector<uint8_t> f(24 + 8 + 20, 0);
    uint8_t              d[RTW88_TX_DESCRIPTOR];

    f[0] = 0x08;
    f[1] = 0x41;
    std::memcpy(f.data() + 4, router, 6);
    rtw88_tx_data_descriptor(d, f.data(), f.size(), RTW88_RATE_6M + 4, false);

    uint32_t w1 = le32(d + 4);

    rtw88_tx_encrypt(d);

    // The security type, 3 for CCMP, in bits 22 and 23 of the second word; the frame's size with its CCMP header and
    // without the MIC the chip adds; the checksum reckoned again over the first 32 bytes.
    EXPECT_EQ(le32(d + 4), w1 | 0x00C00000u);
    EXPECT_EQ(le32(d + 4), 0x00C60000u);
    EXPECT_EQ(le32(d) & 0xFFFF, 24u + 8 + 20);

    uint16_t sum = 0;

    for(int i = 0; i < 32; i += 2) sum ^= uint16_t(d[i] | d[i + 1] << 8);

    EXPECT_EQ(sum, 0);
}

/** A protected data frame to @p to with a CCMP header of key ID @p id, as the descriptor's flags tell it. */
struct Received
{
    std::vector<uint8_t> bytes;
    rtw88_rx_frame       f = {};

    Received(const uint8_t *to, unsigned id, bool decrypted, bool swdec = false, bool icv = false, uint8_t fc0 = 0x08)
        : bytes(24 + 8 + 20 + 8, 0)
    {
        bytes[0] = fc0;
        bytes[1] = 0x42;
        std::memcpy(bytes.data() + 4, to, 6);
        bytes[24]   = 1;
        bytes[27]   = uint8_t(id << 6 | 0x20);
        f.frame     = bytes.data();
        f.length    = uint32_t(bytes.size());
        f.enc_type  = 4;
        f.swdec     = swdec;
        f.decrypted = decrypted;
        f.icv_error = icv;
    }
};

unsigned check(const Received &r, int pairwise_index, uint8_t group_keys)
{ return rtw88_rx_security(&r.f, pairwise_index, group_keys); }

TEST(Rtw88Sec, FramesReceivedByTheirFlags)
{
    // No key in the CAM: as they came, the chip having decrypted nothing.
    EXPECT_EQ(check(Received(station, 0, false, true), -1, 0), unsigned(RTW88_RX_AS_IS));

    // The pairwise key 0 and group key 1 in the CAM: decrypted frames are the chip's.
    EXPECT_EQ(check(Received(station, 0, true), 0, 0x02), unsigned(RTW88_RX_DECRYPTED));
    EXPECT_EQ(check(Received(all, 1, true), 0, 0x02), unsigned(RTW88_RX_DECRYPTED));

    // Left for software (SWDEC), or with a wrong ICV, though the chip has the key: dropped.
    EXPECT_EQ(check(Received(station, 0, false, true), 0, 0x02), unsigned(RTW88_RX_DROP));
    EXPECT_EQ(check(Received(station, 0, true, false, true), 0, 0x02), unsigned(RTW88_RX_DROP));

    // A group key the CAM does not have: for the layer.
    EXPECT_EQ(check(Received(all, 2, false, true), 0, 0x02), unsigned(RTW88_RX_AS_IS));

    // A unicast frame of a group key's ID: dropped, even decrypted.
    EXPECT_EQ(check(Received(station, 1, true), 0, 0x02), unsigned(RTW88_RX_DROP));

    // Protected management frames: the layer's, as they came; one the chip decrypted, dropped.
    EXPECT_EQ(check(Received(station, 0, false, true, false, 0xD0), 0, 0x02), unsigned(RTW88_RX_AS_IS));
    EXPECT_EQ(check(Received(station, 0, true, false, false, 0xD0), 0, 0x02), unsigned(RTW88_RX_DROP));

    // A frame in the clear.
    Received clear(station, 0, false);

    clear.bytes[1] = 0x02;
    EXPECT_EQ(rtw88_rx_security(&clear.f, 0, 0x02), unsigned(RTW88_RX_AS_IS));
}

/** The descriptor's flags of a bulk IN transfer, as the driver gets them: decrypted is SWDEC clear with a cipher. */
TEST(Rtw88Sec, DescriptorFlags)
{
    Received                    frame(station, 0, false);
    std::vector<rtw88_rx_frame> got;
    std::vector<uint8_t>        t;
    rtw88_rx_stats              stats = {};

    // Three frames: decrypted (cipher 4, SWDEC clear), left for software (SWDEC), and of a wrong ICV.
    for(uint32_t flags : {4u << 20, 4u << 20 | 1u << 27, 4u << 20 | 1u << 15})
    {
        uint8_t d[RTW88_RX_DESCRIPTOR] = {};
        size_t  len                    = frame.bytes.size() + RTW88_FCS;
        size_t  at                     = t.size();

        d[0] = uint8_t(len);
        d[1] = uint8_t(len >> 8);
        d[2] = uint8_t(flags >> 16);
        d[3] = uint8_t(flags >> 24);
        d[1] |= uint8_t(flags >> 8);
        t.insert(t.end(), d, d + sizeof(d));
        t.insert(t.end(), frame.bytes.begin(), frame.bytes.end());
        t.insert(t.end(), RTW88_FCS, 0);
        t.resize(at + ((t.size() - at + 7) & ~size_t(7)));
    }

    t.insert(t.end(), RTW88_RX_DESCRIPTOR, 0);

    auto handler = [](void *context, const rtw88_rx_frame *f)
    { static_cast<std::vector<rtw88_rx_frame> *>(context)->push_back(*f); };

    ASSERT_EQ(rtw88_rx_transfer(t.data(), uint32_t(t.size()), 0, handler, &got, &stats), 3u);
    EXPECT_TRUE(got[0].decrypted);
    EXPECT_EQ(got[0].enc_type, 4);
    EXPECT_FALSE(got[1].decrypted);
    EXPECT_TRUE(got[1].swdec);
    EXPECT_TRUE(got[2].icv_error);
    EXPECT_EQ(rtw88_rx_security(&got[0], 0, 0), unsigned(RTW88_RX_DECRYPTED));
    EXPECT_EQ(rtw88_rx_security(&got[1], 0, 0), unsigned(RTW88_RX_DROP));
    EXPECT_EQ(rtw88_rx_security(&got[2], 0, 0), unsigned(RTW88_RX_DROP));
    EXPECT_EQ(got[0].length, frame.bytes.size());
    EXPECT_EQ(stats.decrypted, 2u);  // The ICV's too: SWDEC clear, with a cipher.
    EXPECT_EQ(stats.icv_errors, 1u);
}

}  // namespace