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
 * @file msbc_tests.cpp
 * @brief Unit tests for BTAUDIO.SYS's mSBC packets, from its own msbc.c and sbc.c: H2 headers, SCO data cut and
 * damaged as controllers deliver it, and the concealment of lost frames (D384).
 *
 * The frames' coding itself is proven in sbc_tests.cpp, against the floating point decoder and FFmpeg's frames.
 */

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

#include "msbc.h"

namespace
{

/** A 1 kHz tone at 16 kHz, as the kernel's stereo. */
std::vector<int16_t> tone(unsigned packets)
{
    std::vector<int16_t> pcm;

    for(unsigned i = 0; i < packets * MSBC_SAMPLES; i++)
    {
        auto sample = (int16_t)std::lround(16000 * std::sin(2 * M_PI * 1000 * i / 16000.0));

        pcm.push_back(sample);
        pcm.push_back(sample);
    }

    return pcm;
}

/** The packets the encoder makes of @p pcm, one after another. */
std::vector<uint8_t> packets(const std::vector<int16_t> &pcm)
{
    msbc_encoder         encoder;
    std::vector<uint8_t> out;

    msbc_encoder_init(&encoder);

    for(size_t at = 0; at + 2 * MSBC_SAMPLES <= pcm.size(); at += 2 * MSBC_SAMPLES)
    {
        uint8_t packet[MSBC_PACKET];

        msbc_encode(&encoder, &pcm[at], packet);
        out.insert(out.end(), packet, packet + MSBC_PACKET);
    }

    return out;
}

/** Feeds @p data in pieces of @p piece bytes, gathering what comes out. */
std::vector<int16_t> receive(msbc_decoder &decoder, const std::vector<uint8_t> &data, size_t piece)
{
    std::vector<int16_t> out, pcm((piece / MSBC_FRAME_LENGTH + 4) * MSBC_SAMPLES);

    for(size_t at = 0; at < data.size(); at += piece)
    {
        size_t length = std::min(piece, data.size() - at);
        size_t got    = msbc_receive(&decoder, &data[at], length, pcm.data(), pcm.size());

        EXPECT_EQ(got % MSBC_SAMPLES, 0u);
        out.insert(out.end(), pcm.begin(), pcm.begin() + (long)got);
    }

    return out;
}

/** The decoded signal's ratio to its error against the tone, at the delay that gives the best. */
double snr(const std::vector<int16_t> &pcm, const std::vector<int16_t> &decoded, size_t from = 480,
           size_t to = SIZE_MAX)
{
    double best = -1000;

    for(size_t delay = 0; delay < 200; delay++)
    {
        double signal = 0, error = 0;

        for(size_t i = from; i < std::min(to, pcm.size() / 2) && i + delay < decoded.size(); i++)
        {
            double s = pcm[2 * i], e = decoded[i + delay] - s;

            signal += s * s;
            error += e * e;
        }

        if(error > 0) best = std::max(best, 10 * std::log10(signal / error));
    }

    return best;
}

TEST(MsbcPackets, H2Headers)
{
    EXPECT_EQ(msbc_h2(0), 0x08);
    EXPECT_EQ(msbc_h2(1), 0x38);
    EXPECT_EQ(msbc_h2(2), 0xC8);
    EXPECT_EQ(msbc_h2(3), 0xF8);
    EXPECT_EQ(msbc_h2(4), 0x08);

    for(unsigned i = 0; i < 4; i++) EXPECT_EQ(msbc_h2_sequence(msbc_h2(i)), (int)i);

    EXPECT_EQ(msbc_h2_sequence(0x00), -1);
    EXPECT_EQ(msbc_h2_sequence(0x18), -1);
}

TEST(MsbcPackets, CutAsControllersCutThem)
{
    // USB's isochronous SCO comes in 24 or 48 bytes, HCI's SCO packets in 60, and anything may come byte by byte.
    std::vector<int16_t> pcm  = tone(100);
    std::vector<uint8_t> data = packets(pcm);

    for(size_t piece : {(size_t)1, (size_t)24, (size_t)48, (size_t)60, (size_t)72, data.size()})
    {
        msbc_decoder decoder;

        msbc_decoder_init(&decoder);

        std::vector<int16_t> out = receive(decoder, data, piece);

        EXPECT_EQ(out.size(), 100u * MSBC_SAMPLES) << piece;
        EXPECT_EQ(decoder.frames, 100u);
        EXPECT_EQ(decoder.concealed, 0u);
        EXPECT_GT(snr(pcm, out), 30) << piece;
    }
}

TEST(MsbcPackets, FindsItsStepAgainAfterNoise)
{
    std::vector<int16_t> pcm  = tone(20);
    std::vector<uint8_t> data = packets(pcm);

    // Garbage before the first header, and the padding of a packet missing.
    data.insert(data.begin(), {0x00, 0x01, 0x55, 0xAD, 0x01, 0x08, 0x12});
    data.erase(data.begin() + 7 + 5 * MSBC_PACKET - 1);

    msbc_decoder decoder;

    msbc_decoder_init(&decoder);

    std::vector<int16_t> out = receive(decoder, data, 24);

    EXPECT_EQ(out.size(), 20u * MSBC_SAMPLES);
    EXPECT_EQ(decoder.frames, 20u);
    EXPECT_EQ(decoder.concealed, 0u);
}

TEST(MsbcPackets, LostPacketsConcealed)
{
    std::vector<int16_t> pcm  = tone(40);
    std::vector<uint8_t> data = packets(pcm);

    // Packets 10 and 11 lost: the sequence jumps from 1 to 0, and two frames are made up in their place.
    data.erase(data.begin() + 10 * MSBC_PACKET, data.begin() + 12 * MSBC_PACKET);

    msbc_decoder decoder;

    msbc_decoder_init(&decoder);

    std::vector<int16_t> out = receive(decoder, data, 60);

    ASSERT_EQ(out.size(), 40u * MSBC_SAMPLES);
    EXPECT_EQ(decoder.frames, 38u);
    EXPECT_EQ(decoder.concealed, 2u);

    // The concealed frames repeat the last one, fading: half its level, then a quarter.
    for(unsigned i = 0; i < MSBC_SAMPLES; i++)
    {
        EXPECT_EQ(out[10 * MSBC_SAMPLES + i], out[9 * MSBC_SAMPLES + i] >> 1);
        EXPECT_EQ(out[11 * MSBC_SAMPLES + i], out[9 * MSBC_SAMPLES + i] >> 2);
    }

    // What comes after is the tone again.
    EXPECT_GT(snr(pcm, out, 13 * MSBC_SAMPLES), 30);
}

TEST(MsbcPackets, DamagedFramesConcealed)
{
    std::vector<int16_t> pcm  = tone(20);
    std::vector<uint8_t> data = packets(pcm);

    data[5 * MSBC_PACKET + 2 + 5] ^= 0x10;  // A scale factor: the CRC fails.

    msbc_decoder decoder;

    msbc_decoder_init(&decoder);

    std::vector<int16_t> out = receive(decoder, data, 60);

    EXPECT_EQ(out.size(), 20u * MSBC_SAMPLES);
    EXPECT_EQ(decoder.crc_errors, 1u);
    EXPECT_EQ(decoder.concealed, 1u);
    EXPECT_EQ(decoder.frames, 19u);
}

TEST(MsbcPackets, ConcealmentFadesToSilence)
{
    msbc_decoder decoder;
    int16_t      out[MSBC_SAMPLES];

    msbc_decoder_init(&decoder);

    for(unsigned i = 0; i < MSBC_SAMPLES; i++) decoder.last[i] = 8000;

    for(int16_t level : {4000, 2000, 1000, 0, 0})
    {
        msbc_conceal(&decoder, out);
        EXPECT_EQ(out[0], level);
        EXPECT_EQ(out[MSBC_SAMPLES - 1], level);
    }

    EXPECT_EQ(decoder.concealed, 5u);
}

TEST(MsbcPackets, NoMoreThanTheRoomGiven)
{
    std::vector<uint8_t> data = packets(tone(4));
    msbc_decoder         decoder;
    int16_t              out[MSBC_SAMPLES * 2];

    msbc_decoder_init(&decoder);
    EXPECT_EQ(msbc_receive(&decoder, data.data(), data.size(), out, MSBC_SAMPLES * 2), 2u * MSBC_SAMPLES);
    EXPECT_EQ(msbc_receive(&decoder, data.data(), 0, out, MSBC_SAMPLES * 2), 0u);
}

}  // namespace