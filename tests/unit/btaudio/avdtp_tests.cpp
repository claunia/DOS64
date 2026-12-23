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
 * @file avdtp_tests.cpp
 * @brief Unit tests for BTAUDIO.SYS's AVDTP packets, from its own avdtp.c: signalling built, fragmented, put together
 * and taken apart, SBC's configuration chosen, and media packets.
 */

#include <gtest/gtest.h>

#include <vector>

#include "avdtp.h"

namespace
{

std::vector<uint8_t> bytes(const uint8_t *data, size_t length) { return std::vector<uint8_t>(data, data + length); }

TEST(Avdtp, Commands)
{
    uint8_t out[64];

    // Discover, label 3: header 30h (label 3, single, command), signal 01h.
    ASSERT_EQ(avdtp_discover(out, sizeof(out), 3), 2u);
    EXPECT_EQ(bytes(out, 2), (std::vector<uint8_t>{0x30, 0x01}));

    // The commands of one SEID: it goes in the top six bits.
    struct
    {
        uint8_t signal;
    } signals[] = {{AVDTP_GET_CAPABILITIES},
                   {AVDTP_GET_ALL_CAPABILITIES},
                   {AVDTP_OPEN},
                   {AVDTP_START},
                   {AVDTP_SUSPEND},
                   {AVDTP_CLOSE},
                   {AVDTP_ABORT},
                   {AVDTP_GET_CONFIGURATION}};

    for(const auto &s : signals)
    {
        ASSERT_EQ(avdtp_seid_command(out, sizeof(out), 15, s.signal, 0x05), 3u);
        EXPECT_EQ(bytes(out, 3), (std::vector<uint8_t>{0xF0, s.signal, 0x14}));
    }

    // Set Configuration: ACP 1, INT 2, media transport, SBC 48 kHz joint stereo 16 blocks 8 subbands loudness, bitpools
    // 2 to 51, and delay reporting.
    const uint8_t sbc[4] = {0x11, 0x15, 2, 51};

    ASSERT_EQ(avdtp_set_configuration(out, sizeof(out), 1, 1, 2, sbc, true), 16u);
    EXPECT_EQ(bytes(out, 16), (std::vector<uint8_t>{0x10, 0x03, 0x04, 0x08, 0x01, 0x00, 0x07, 0x06, 0x00, 0x00, 0x11,
                                                    0x15, 0x02, 0x33, 0x08, 0x00}));
    ASSERT_EQ(avdtp_set_configuration(out, sizeof(out), 1, 1, 2, sbc, false), 14u);
    EXPECT_EQ(avdtp_set_configuration(out, 13, 1, 1, 2, sbc, false), 0u);

    // Delay Report: 150.0 ms is 1500 tenths.
    ASSERT_EQ(avdtp_delay_report(out, sizeof(out), 2, 1, 1500), 5u);
    EXPECT_EQ(bytes(out, 5), (std::vector<uint8_t>{0x20, 0x0D, 0x04, 0x05, 0xDC}));

    // A response accepting, and one rejecting with an error code.
    uint8_t code = AVDTP_BAD_STATE;

    ASSERT_EQ(avdtp_build(out, sizeof(out), 2, AVDTP_ACCEPT, AVDTP_DELAY_REPORT, nullptr, 0), 2u);
    EXPECT_EQ(bytes(out, 2), (std::vector<uint8_t>{0x22, 0x0D}));
    ASSERT_EQ(avdtp_build(out, sizeof(out), 2, AVDTP_REJECT, AVDTP_OPEN, &code, 1), 3u);
    EXPECT_EQ(bytes(out, 3), (std::vector<uint8_t>{0x23, 0x06, 0x31}));
}

TEST(Avdtp, SinglePacketsTakenApart)
{
    avdtp_assembler assembler;
    avdtp_message   message;

    avdtp_assembler_reset(&assembler);

    // A Discover response of label 3: a sink of audio, SEID 1, free; a source, SEID 2, in use.
    const uint8_t discover[] = {0x32, 0x01, 0x04, 0x08, 0x0A, 0x00};

    ASSERT_EQ(avdtp_receive(&assembler, discover, sizeof(discover), &message), 1);
    EXPECT_EQ(message.label, 3);
    EXPECT_EQ(message.type, AVDTP_ACCEPT);
    EXPECT_EQ(message.signal, AVDTP_DISCOVER);

    avdtp_sep seps[AVDTP_SEPS_MAX];

    ASSERT_EQ(avdtp_parse_discover(&message, seps, AVDTP_SEPS_MAX), 2u);
    EXPECT_EQ(seps[0].seid, 1);
    EXPECT_FALSE(seps[0].in_use);
    EXPECT_EQ(seps[0].media_type, AVDTP_MEDIA_AUDIO);
    EXPECT_EQ(seps[0].tsep, AVDTP_TSEP_SINK);
    EXPECT_EQ(seps[1].seid, 2);
    EXPECT_TRUE(seps[1].in_use);
    EXPECT_EQ(seps[1].tsep, AVDTP_TSEP_SOURCE);
    EXPECT_EQ(avdtp_parse_discover(&message, seps, 1), 1u);

    // A Get All Capabilities response: media transport, SBC (everything, bitpools 2 to 53), content protection (SCMS-T)
    // and delay reporting.
    const uint8_t      caps[] = {0x42, 0x0C, 0x01, 0x00, 0x07, 0x06, 0x00, 0x00, 0xFF,
                                 0xFF, 0x02, 0x35, 0x04, 0x02, 0x02, 0x00, 0x08, 0x00};
    avdtp_capabilities c;

    ASSERT_EQ(avdtp_receive(&assembler, caps, sizeof(caps), &message), 1);
    EXPECT_EQ(message.signal, AVDTP_GET_ALL_CAPABILITIES);
    ASSERT_TRUE(avdtp_parse_capabilities(message.params, message.length, &c));
    EXPECT_TRUE(c.media_transport);
    EXPECT_TRUE(c.content_protection);
    EXPECT_TRUE(c.delay_reporting);
    EXPECT_FALSE(c.reporting);
    EXPECT_TRUE(c.codec);
    ASSERT_TRUE(c.has_sbc);
    EXPECT_EQ(bytes(c.sbc, 4), (std::vector<uint8_t>{0xFF, 0xFF, 0x02, 0x35}));

    // A capability running past the end; a codec that is not SBC (MPEG-2,4 AAC).
    EXPECT_FALSE(avdtp_parse_capabilities(message.params, message.length - 1, &c));

    const uint8_t aac[] = {0x07, 0x08, 0x00, 0x02, 0x80, 0x01, 0x8C, 0x84, 0xE2, 0x00};

    ASSERT_TRUE(avdtp_parse_capabilities(aac, sizeof(aac), &c));
    EXPECT_TRUE(c.codec);
    EXPECT_EQ(c.codec_type, 0x02);
    EXPECT_FALSE(c.has_sbc);

    // A Set Configuration reject: the service category, then the error code.
    const uint8_t reject[] = {0x13, 0x03, 0x07, 0x29};

    ASSERT_EQ(avdtp_receive(&assembler, reject, sizeof(reject), &message), 1);
    EXPECT_EQ(message.type, AVDTP_REJECT);
    EXPECT_EQ(avdtp_error_code(&message), AVDTP_UNSUPPORTED_CONFIGURATION);

    // A sink's Delay Report command.
    const uint8_t delay[] = {0x50, 0x0D, 0x04, 0x07, 0xD0};
    uint8_t       seid;
    uint16_t      tenths;

    ASSERT_EQ(avdtp_receive(&assembler, delay, sizeof(delay), &message), 1);
    EXPECT_EQ(message.type, AVDTP_COMMAND);
    ASSERT_TRUE(avdtp_parse_delay_report(&message, &seid, &tenths));
    EXPECT_EQ(seid, 1);
    EXPECT_EQ(tenths, 2000);

    // Thrown away: empty, no signal, the reserved signal 0.
    const uint8_t reserved[] = {0x10, 0x00};

    EXPECT_EQ(avdtp_receive(&assembler, reserved, 0, &message), -1);
    EXPECT_EQ(avdtp_receive(&assembler, reserved, 1, &message), -1);
    EXPECT_EQ(avdtp_receive(&assembler, reserved, 2, &message), -1);
}

TEST(Avdtp, FragmentedMessages)
{
    // A Get All Capabilities response of 2 + 40 bytes through an MTU of 16: a start of 13 bytes of parameters, then
    // packets of 15.
    std::vector<uint8_t> params(40);

    for(size_t i = 0; i < params.size(); i++) params[i] = (uint8_t)i;

    uint8_t message[64], packet[64];
    size_t  length = avdtp_build(message, sizeof(message), 7, AVDTP_ACCEPT, AVDTP_GET_ALL_CAPABILITIES, params.data(),
                                 params.size());

    ASSERT_EQ(length, 42u);
    EXPECT_EQ(avdtp_packets(length, 64), 1u);
    EXPECT_EQ(avdtp_packets(length, 42), 1u);
    ASSERT_EQ(avdtp_packets(length, 16), 3u);  // 13 + 15 + 12.
    EXPECT_EQ(avdtp_packets(length, 3), 0u);

    avdtp_assembler assembler;
    avdtp_message   whole;

    avdtp_assembler_reset(&assembler);

    std::vector<std::vector<uint8_t>> packets;

    for(unsigned i = 0; i < 3; i++)
    {
        size_t n = avdtp_packet(message, length, 16, i, packet, sizeof(packet));

        ASSERT_GT(n, 0u);
        packets.push_back(bytes(packet, n));
    }

    EXPECT_EQ(avdtp_packet(message, length, 16, 3, packet, sizeof(packet)), 0u);

    // Start: label 7, start, accept; 3 packets; the signal. Continue and end: their header only.
    ASSERT_EQ(packets[0].size(), 16u);
    EXPECT_EQ(packets[0][0], 0x76);
    EXPECT_EQ(packets[0][1], 3);
    EXPECT_EQ(packets[0][2], AVDTP_GET_ALL_CAPABILITIES);
    EXPECT_EQ(packets[0][3], 0);
    ASSERT_EQ(packets[1].size(), 16u);
    EXPECT_EQ(packets[1][0], 0x7A);
    EXPECT_EQ(packets[1][1], 13);
    ASSERT_EQ(packets[2].size(), 13u);
    EXPECT_EQ(packets[2][0], 0x7E);
    EXPECT_EQ(packets[2][12], 39);

    EXPECT_EQ(avdtp_receive(&assembler, packets[0].data(), packets[0].size(), &whole), 0);

    // An Abort may come between them: it is taken, and the message goes on.
    const uint8_t abort[] = {0x80, 0x0A, 0x04};

    ASSERT_EQ(avdtp_receive(&assembler, abort, sizeof(abort), &whole), 1);
    EXPECT_EQ(whole.signal, AVDTP_ABORT);
    EXPECT_EQ(avdtp_receive(&assembler, packets[1].data(), packets[1].size(), &whole), 0);
    ASSERT_EQ(avdtp_receive(&assembler, packets[2].data(), packets[2].size(), &whole), 1);
    EXPECT_EQ(whole.label, 7);
    EXPECT_EQ(whole.type, AVDTP_ACCEPT);
    EXPECT_EQ(whole.signal, AVDTP_GET_ALL_CAPABILITIES);
    EXPECT_EQ(bytes(whole.params, whole.length), params);

    // Out of order: a continue or end with no start, an end too early, a continue where the end must be, another
    // label, a packet longer than the start.
    EXPECT_EQ(avdtp_receive(&assembler, packets[1].data(), packets[1].size(), &whole), -1);
    EXPECT_EQ(avdtp_receive(&assembler, packets[2].data(), packets[2].size(), &whole), -1);

    EXPECT_EQ(avdtp_receive(&assembler, packets[0].data(), packets[0].size(), &whole), 0);
    EXPECT_EQ(avdtp_receive(&assembler, packets[2].data(), packets[2].size(), &whole), -1);

    EXPECT_EQ(avdtp_receive(&assembler, packets[0].data(), packets[0].size(), &whole), 0);
    EXPECT_EQ(avdtp_receive(&assembler, packets[1].data(), packets[1].size(), &whole), 0);
    EXPECT_EQ(avdtp_receive(&assembler, packets[1].data(), packets[1].size(), &whole), -1);

    std::vector<uint8_t> other = packets[1];

    other[0] = (uint8_t)(0x10 | (other[0] & 0x0F));
    EXPECT_EQ(avdtp_receive(&assembler, packets[0].data(), packets[0].size(), &whole), 0);
    EXPECT_EQ(avdtp_receive(&assembler, other.data(), other.size(), &whole), -1);

    std::vector<uint8_t> longer = packets[1];

    longer.push_back(0);
    EXPECT_EQ(avdtp_receive(&assembler, packets[0].data(), packets[0].size(), &whole), 0);
    EXPECT_EQ(avdtp_receive(&assembler, longer.data(), longer.size(), &whole), -1);

    // A new start drops the message begun.
    EXPECT_EQ(avdtp_receive(&assembler, packets[0].data(), packets[0].size(), &whole), 0);
    EXPECT_EQ(avdtp_receive(&assembler, packets[0].data(), packets[0].size(), &whole), 0);
    EXPECT_EQ(avdtp_receive(&assembler, packets[1].data(), packets[1].size(), &whole), 0);
    EXPECT_EQ(avdtp_receive(&assembler, packets[2].data(), packets[2].size(), &whole), 1);
}

TEST(Avdtp, SbcConfigurationChosen)
{
    uint8_t    chosen[4];
    sbc_config cfg;

    // Everything, bitpools 2 to 53: 48 kHz joint stereo, 16 blocks, 8 subbands, loudness, bitpool 51.
    const uint8_t all[4] = {0xFF, 0xFF, 2, 53};

    ASSERT_TRUE(avdtp_sbc_choose(all, chosen, &cfg));
    EXPECT_EQ(bytes(chosen, 4), (std::vector<uint8_t>{0x11, 0x15, 2, 51}));
    EXPECT_EQ(cfg.frequency, SBC_FREQ_48000);
    EXPECT_EQ(cfg.mode, SBC_MODE_JOINT_STEREO);
    EXPECT_EQ(cfg.blocks, 16);
    EXPECT_EQ(cfg.subbands, 8);
    EXPECT_EQ(cfg.allocation, SBC_ALLOCATION_LOUDNESS);
    EXPECT_EQ(cfg.bitpool, 51);

    // 44.1 kHz only, stereo, 12 blocks, SNR, a sink that takes up to 35.
    const uint8_t some[4] = {AVDTP_SBC_44100 | AVDTP_SBC_STEREO | AVDTP_SBC_MONO,
                             AVDTP_SBC_BLOCKS_12 | AVDTP_SBC_BLOCKS_4 | AVDTP_SBC_SUBBANDS_8 | AVDTP_SBC_SNR, 10, 35};

    ASSERT_TRUE(avdtp_sbc_choose(some, chosen, &cfg));
    EXPECT_EQ(bytes(chosen, 4), (std::vector<uint8_t>{0x22, 0x26, 10, 35}));
    EXPECT_EQ(cfg.frequency, SBC_FREQ_44100);
    EXPECT_EQ(cfg.mode, SBC_MODE_STEREO);
    EXPECT_EQ(cfg.blocks, 12);
    EXPECT_EQ(cfg.allocation, SBC_ALLOCATION_SNR);
    EXPECT_EQ(cfg.bitpool, 35);

    // Mono at 44.1 kHz: high quality is 31; four subbands cap a channel at 64, which a large minimum may not pass.
    const uint8_t mono[4] = {AVDTP_SBC_44100 | AVDTP_SBC_MONO, 0x18 | AVDTP_SBC_LOUDNESS, 2, 250};

    ASSERT_TRUE(avdtp_sbc_choose(mono, chosen, &cfg));
    EXPECT_EQ(cfg.bitpool, 31);
    EXPECT_EQ(cfg.subbands, 4);

    const uint8_t high[4] = {AVDTP_SBC_44100 | AVDTP_SBC_MONO, 0x18 | AVDTP_SBC_LOUDNESS, 60, 250};

    ASSERT_TRUE(avdtp_sbc_choose(high, chosen, &cfg));
    EXPECT_EQ(cfg.bitpool, 60);

    const uint8_t too_high[4] = {AVDTP_SBC_44100 | AVDTP_SBC_MONO, 0x18 | AVDTP_SBC_LOUDNESS, 65, 250};

    EXPECT_FALSE(avdtp_sbc_choose(too_high, chosen, &cfg));

    // Nothing shared: no frequency; a maximum under the minimum.
    const uint8_t none[4] = {0x0F, 0xFF, 2, 53}, crossed[4] = {0xFF, 0xFF, 40, 30};

    EXPECT_FALSE(avdtp_sbc_choose(none, chosen, &cfg));
    EXPECT_FALSE(avdtp_sbc_choose(crossed, chosen, &cfg));

    // A configuration must have one bit a field.
    const uint8_t two_rates[4] = {0x31, 0x15, 2, 53}, one_rate[4] = {0x21, 0x15, 2, 53};

    EXPECT_FALSE(avdtp_sbc_config(two_rates, 53, &cfg));
    EXPECT_TRUE(avdtp_sbc_config(one_rate, 53, &cfg));
    EXPECT_EQ(cfg.frequency, SBC_FREQ_44100);
}

TEST(Avdtp, MediaPackets)
{
    // Frames of 119 bytes (44.1 kHz joint stereo at bitpool 53), 128 samples each, through L2CAP's default 672.
    std::vector<uint8_t> frames(5 * 119);

    for(size_t i = 0; i < frames.size(); i++) frames[i] = (uint8_t)(i * 7);

    ASSERT_EQ(avdtp_media_frames(119, 672), 5u);
    EXPECT_EQ(avdtp_media_frames(119, 132), 1u);
    EXPECT_EQ(avdtp_media_frames(119, 131), 0u);
    EXPECT_EQ(avdtp_media_frames(10, 4096), 15u);

    avdtp_media media;
    uint8_t     out[1024];

    avdtp_media_init(&media, 0xFFFF, 1000, 0x12345678);

    size_t length = avdtp_media_packet(&media, frames.data(), 119, 5, 128, 672, out, sizeof(out));

    ASSERT_EQ(length, 12u + 1 + 5 * 119);
    EXPECT_EQ(bytes(out, 13),
              (std::vector<uint8_t>{0x80, 0x60, 0xFF, 0xFF, 0x00, 0x00, 0x03, 0xE8, 0x12, 0x34, 0x56, 0x78, 0x05}));
    EXPECT_EQ(bytes(out + 13, 5 * 119), frames);
    EXPECT_EQ(media.sequence, 0);
    EXPECT_EQ(media.timestamp, 1000u + 5 * 128);

    EXPECT_EQ(avdtp_media_packet(&media, frames.data(), 119, 5, 128, 600, out, sizeof(out)), 0u);
    EXPECT_EQ(avdtp_media_packet(&media, frames.data(), 119, 0, 128, 672, out, sizeof(out)), 0u);
    EXPECT_EQ(avdtp_media_packet(&media, frames.data(), 119, 16, 128, 4096, out, sizeof(out)), 0u);

    // A frame of 119 bytes through an MTU of 60: fragments of 47, 47 and 25, all with the frame's timestamp.
    ASSERT_EQ(avdtp_media_fragments(119, 60), 3u);
    avdtp_media_init(&media, 10, 5000, 1);

    std::vector<uint8_t> joined;

    for(unsigned i = 0; i < 3; i++)
    {
        length = avdtp_media_fragment(&media, frames.data(), 119, 128, 60, i, out, sizeof(out));
        ASSERT_EQ(length, i < 2 ? 60u : 13u + 25);
        EXPECT_EQ(out[3], 10 + i);  // Sequence.
        EXPECT_EQ(out[6] << 8 | out[7], 5000);
        EXPECT_EQ(out[12], (i == 0 ? 0xC3 : i == 1 ? 0x82 : 0xA1));
        joined.insert(joined.end(), out + 13, out + length);
    }

    EXPECT_EQ(joined, bytes(frames.data(), 119));
    EXPECT_EQ(media.timestamp, 5128u);
    EXPECT_EQ(avdtp_media_fragment(&media, frames.data(), 119, 128, 60, 3, out, sizeof(out)), 0u);
    EXPECT_EQ(avdtp_media_fragments(119, 13), 0u);
}

}  // namespace