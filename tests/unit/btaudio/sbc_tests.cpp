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
 * @file sbc_tests.cpp
 * @brief Unit tests for BTAUDIO.SYS's SBC encoder, from its own sbc.c, against a decoder written here.
 *
 * The decoder is this file's own, in floating point, written from A2DP 1.3.2's appendix B apart from the encoder: its
 * header and CRC, scale factors, bit allocation, reconstruction, joint processing and synthesis filter (figure 12.3).
 * It is proven first on frames FFmpeg's SBC encoder made of the same signals (data/: a sine at 44.1 kHz and noise at
 * 48 kHz, stereo, 16 blocks, 8 subbands, bitpools 54 and 52; and a sine at 32 kHz, mono, 12 blocks, 4 subbands,
 * bitpool 12), then decodes the encoder's frames, which must give the signal back above a signal-to-noise ratio.
 * It decodes mSBC's frames too, proven on FFmpeg's (data/tone16.msbc: tones of 1 and 3 kHz at 16 kHz, which the
 * encoder makes again byte for byte), and proves msbc.c's decoder, in integers, against itself.
 */

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

#include "msbc.h"
#include "sbc.h"

namespace
{

// ---- The test's own decoder -------------------------------------------------------------------------------------

/// Tables 12.23 and 12.24, as the specification prints them.
const double proto_4_40[40] = {
    0.00000000E+00,  5.36548976E-04,  1.49188357E-03, 2.73370904E-03,  3.83720193E-03,  3.89205149E-03,  1.86581691E-03,
    -3.06012286E-03, 1.09137620E-02,  2.04385087E-02, 2.88757392E-02,  3.21939290E-02,  2.58767811E-02,  6.13245186E-03,
    -2.88217274E-02, -7.76463494E-02, 1.35593274E-01, 1.94987841E-01,  2.46636662E-01,  2.81828203E-01,  2.94315332E-01,
    2.81828203E-01,  2.46636662E-01,  1.94987841E-01, -1.35593274E-01, -7.76463494E-02, -2.88217274E-02, 6.13245186E-03,
    2.58767811E-02,  3.21939290E-02,  2.88757392E-02, 2.04385087E-02,  -1.09137620E-02, -3.06012286E-03, 1.86581691E-03,
    3.89205149E-03,  3.83720193E-03,  2.73370904E-03, 1.49188357E-03,  5.36548976E-04,
};

const double proto_8_80[80] = {
    0.00000000E+00,  1.56575398E-04,  3.43256425E-04,  5.54620202E-04,  8.23919506E-04,  1.13992507E-03,
    1.47640169E-03,  1.78371725E-03,  2.01182542E-03,  2.10371989E-03,  1.99454554E-03,  1.61656283E-03,
    9.02154502E-04,  -1.78805361E-04, -1.64973098E-03, -3.49717454E-03, 5.65949473E-03,  8.02941163E-03,
    1.04584443E-02,  1.27472335E-02,  1.46525263E-02,  1.59045603E-02,  1.62208471E-02,  1.53184106E-02,
    1.29371806E-02,  8.85757540E-03,  2.92408442E-03,  -4.91578024E-03, -1.46404076E-02, -2.61098752E-02,
    -3.90751381E-02, -5.31873032E-02, 6.79989431E-02,  8.29847578E-02,  9.75753918E-02,  1.11196689E-01,
    1.23264548E-01,  1.33264415E-01,  1.40753505E-01,  1.45389847E-01,  1.46955068E-01,  1.45389847E-01,
    1.40753505E-01,  1.33264415E-01,  1.23264548E-01,  1.11196689E-01,  9.75753918E-02,  8.29847578E-02,
    -6.79989431E-02, -5.31873032E-02, -3.90751381E-02, -2.61098752E-02, -1.46404076E-02, -4.91578024E-03,
    2.92408442E-03,  8.85757540E-03,  1.29371806E-02,  1.53184106E-02,  1.62208471E-02,  1.59045603E-02,
    1.46525263E-02,  1.27472335E-02,  1.04584443E-02,  8.02941163E-03,  -5.65949473E-03, -3.49717454E-03,
    -1.64973098E-03, -1.78805361E-04, 9.02154502E-04,  1.61656283E-03,  1.99454554E-03,  2.10371989E-03,
    2.01182542E-03,  1.78371725E-03,  1.47640169E-03,  1.13992507E-03,  8.23919506E-04,  5.54620202E-04,
    3.43256425E-04,  1.56575398E-04,
};

const int loudness_offset4[4][4] = {
    {-1, 0, 0, 0},
    {-2, 0, 0, 1},
    {-2, 0, 0, 1},
    {-2, 0, 0, 1},
};

const int loudness_offset8[4][8] = {
    {-2, 0, 0, 0, 0, 0, 0, 1},
    {-3, 0, 0, 0, 0, 0, 1, 2},
    {-4, 0, 0, 0, 0, 0, 1, 2},
    {-4, 0, 0, 0, 0, 0, 1, 2},
};

struct Bits
{
    const std::vector<uint8_t> &data;
    size_t                      start, bit = 0;

    unsigned get(unsigned count)
    {
        unsigned value = 0;

        while(count-- > 0)
        {
            size_t at = start * 8 + bit++;

            value = value << 1 | (data.at(at / 8) >> (7 - at % 8) & 1);
        }

        return value;
    }
};

/** A frame's header as the decoder read it. */
struct Header
{
    unsigned frequency, blocks, mode, allocation, subbands, bitpool, crc, channels;
    size_t   length;
};

class Decoder
{
public:
    std::vector<double> left, right;  ///< What it decoded, each channel's samples.
    std::vector<Header> headers;      ///< Each frame's header.
    unsigned            crc_errors = 0;
    bool                broken     = false;  ///< A frame shorter than its header said, or bad bits.

    void decode(const std::vector<uint8_t> &stream)
    {
        size_t at = 0;

        while(at + 4 <= stream.size() && !broken)
        {
            if(stream[at] != 0x9C && stream[at] != 0xAD)
            {
                broken = true;
                return;
            }

            at += frame(stream, at);
        }
    }

private:
    double v[2][160] = {};

    /** Section 12.6.3, written as the specification writes it, for each channel or both together. */
    static void allocate(const Header &h, const int sf[2][8], int bits[2][8])
    {
        int  bitneed[2][8];
        bool together = h.mode == 2 || h.mode == 3;

        for(unsigned ch = 0; ch < h.channels; ch++)
            for(unsigned sb = 0; sb < h.subbands; sb++)
            {
                if(h.allocation == 1)
                    bitneed[ch][sb] = sf[ch][sb];
                else if(sf[ch][sb] == 0)
                    bitneed[ch][sb] = -5;
                else
                {
                    int loudness = sf[ch][sb] - (h.subbands == 4 ? loudness_offset4[h.frequency][sb]
                                                                 : loudness_offset8[h.frequency][sb]);

                    bitneed[ch][sb] = loudness > 0 ? loudness / 2 : loudness;
                }
            }

        auto run = [&](unsigned first, unsigned last)
        {
            int bitpool = (int)h.bitpool, max_bitneed = 0;

            for(unsigned ch = first; ch <= last; ch++)
                for(unsigned sb = 0; sb < h.subbands; sb++) max_bitneed = std::max(max_bitneed, bitneed[ch][sb]);

            int bitcount = 0, slicecount = 0, bitslice = max_bitneed + 1;

            do
            {
                bitslice--;
                bitcount += slicecount;
                slicecount = 0;

                for(unsigned ch = first; ch <= last; ch++)
                    for(unsigned sb = 0; sb < h.subbands; sb++)
                    {
                        if(bitneed[ch][sb] > bitslice + 1 && bitneed[ch][sb] < bitslice + 16)
                            slicecount++;
                        else if(bitneed[ch][sb] == bitslice + 1)
                            slicecount += 2;
                    }
            } while(bitcount + slicecount < bitpool);

            if(bitcount + slicecount == bitpool)
            {
                bitcount += slicecount;
                bitslice--;
            }

            for(unsigned ch = first; ch <= last; ch++)
                for(unsigned sb = 0; sb < h.subbands; sb++)
                    bits[ch][sb] = bitneed[ch][sb] < bitslice + 2 ? 0 : std::min(bitneed[ch][sb] - bitslice, 16);

            unsigned ch = first, sb = 0;

            while(bitcount < bitpool && sb < h.subbands)
            {
                if(bits[ch][sb] >= 2 && bits[ch][sb] < 16)
                {
                    bits[ch][sb]++;
                    bitcount++;
                }
                else if(bitneed[ch][sb] == bitslice + 1 && bitpool > bitcount + 1)
                {
                    bits[ch][sb] = 2;
                    bitcount += 2;
                }

                if(ch == last)
                {
                    ch = first;
                    sb++;
                }
                else
                    ch++;
            }

            ch = first;
            sb = 0;

            while(bitcount < bitpool && sb < h.subbands)
            {
                if(bits[ch][sb] < 16)
                {
                    bits[ch][sb]++;
                    bitcount++;
                }

                if(ch == last)
                {
                    ch = first;
                    sb++;
                }
                else
                    ch++;
            }
        };

        if(together)
            run(0, 1);
        else
            for(unsigned ch = 0; ch < h.channels; ch++) run(ch, ch);
    }

    /** Figure 12.3 on one block of one channel. */
    void synthesise(unsigned ch, unsigned m, const double *s, std::vector<double> &out)
    {
        double *vv = v[ch];

        for(int i = 20 * (int)m - 1; i >= 2 * (int)m; i--) vv[i] = vv[i - 2 * m];

        for(unsigned k = 0; k < 2 * m; k++)
        {
            double sum = 0;

            for(unsigned i = 0; i < m; i++) sum += std::cos((i + 0.5) * (k + m / 2.0) * M_PI / m) * s[i];

            vv[k] = sum;
        }

        double u[80], w[80];

        for(unsigned i = 0; i < 5; i++)
            for(unsigned j = 0; j < m; j++)
            {
                u[i * 2 * m + j]     = vv[i * 4 * m + j];
                u[i * 2 * m + m + j] = vv[i * 4 * m + 3 * m + j];
            }

        for(unsigned i = 0; i < 10 * m; i++) w[i] = u[i] * (m == 4 ? proto_4_40[i] : proto_8_80[i]) * -(double)m;

        for(unsigned j = 0; j < m; j++)
        {
            double sum = 0;

            for(unsigned i = 0; i < 10; i++) sum += w[j + m * i];

            out.push_back(sum);
        }
    }

    size_t frame(const std::vector<uint8_t> &stream, size_t start)
    {
        Bits   in{stream, start};
        Header h{};

        if(in.get(8) == 0xAD)
        {
            // mSBC (HFP 1.8, A.1): two reserved bytes, and settings that are fixed.
            in.get(16);
            h.frequency  = 0;
            h.blocks     = 15;
            h.mode       = 0;
            h.allocation = 0;
            h.subbands   = 8;
            h.bitpool    = 26;
        }
        else
        {
            h.frequency  = in.get(2);
            h.blocks     = (in.get(2) + 1) * 4;
            h.mode       = in.get(2);
            h.allocation = in.get(1);
            h.subbands   = in.get(1) ? 8 : 4;
            h.bitpool    = in.get(8);
        }

        h.crc      = in.get(8);
        h.channels = h.mode == 0 ? 1 : 2;

        unsigned samples =
            h.mode < 2 ? h.blocks * h.channels * h.bitpool : (h.mode == 3 ? h.subbands : 0) + h.blocks * h.bitpool;

        h.length = 4 + 4 * h.subbands * h.channels / 8 + (samples + 7) / 8;

        if(start + h.length > stream.size())
        {
            broken = true;
            return h.length;
        }

        int join[8] = {}, sf[2][8] = {}, bits[2][8] = {};

        if(h.mode == 3)
            for(unsigned sb = 0; sb < h.subbands; sb++) join[sb] = (int)in.get(1);

        for(unsigned ch = 0; ch < h.channels; ch++)
            for(unsigned sb = 0; sb < h.subbands; sb++) sf[ch][sb] = (int)in.get(4);

        // The CRC over the header's second and third bytes and the bits from the fifth to the scale factors' end.
        unsigned crc     = 0x0F;
        size_t   covered = in.bit - 32;
        auto     feed    = [&](unsigned bit)
        {
            unsigned top = (crc >> 7 & 1) ^ bit;

            crc = (crc << 1) & 0xFF;

            if(top) crc ^= 0x1D;
        };

        for(unsigned i = 0; i < 16; i++) feed(stream[start + 1 + i / 8] >> (7 - i % 8) & 1);

        for(size_t i = 0; i < covered; i++) feed(stream[start + 4 + i / 8] >> (7 - i % 8) & 1);

        if(crc != h.crc) crc_errors++;

        allocate(h, sf, bits);

        double sb_sample[16][2][8];

        for(unsigned blk = 0; blk < h.blocks; blk++)
            for(unsigned ch = 0; ch < h.channels; ch++)
                for(unsigned sb = 0; sb < h.subbands; sb++)
                {
                    double levels = std::pow(2.0, bits[ch][sb]) - 1, scale = std::pow(2.0, sf[ch][sb] + 1);

                    if(bits[ch][sb] == 0)
                        sb_sample[blk][ch][sb] = 0;
                    else
                        sb_sample[blk][ch][sb] = scale * ((in.get((unsigned)bits[ch][sb]) * 2.0 + 1.0) / levels - 1.0);
                }

        if(in.bit > h.length * 8) broken = true;

        for(unsigned blk = 0; blk < h.blocks; blk++)
            for(unsigned sb = 0; sb < h.subbands; sb++)
                if(h.mode == 3 && join[sb])
                {
                    double mid = sb_sample[blk][0][sb], side = sb_sample[blk][1][sb];

                    sb_sample[blk][0][sb] = mid + side;
                    sb_sample[blk][1][sb] = mid - side;
                }

        for(unsigned blk = 0; blk < h.blocks; blk++)
        {
            synthesise(0, h.subbands, sb_sample[blk][0], left);

            if(h.channels == 2)
                synthesise(1, h.subbands, sb_sample[blk][1], right);
            else
                right.insert(right.end(), left.end() - h.subbands, left.end());  // Mono: the right is the left.
        }

        headers.push_back(h);
        return h.length;
    }
};

// ---- Signals ----------------------------------------------------------------------------------------------------

/** The signals the FFmpeg frames were made of, made again: a 1 kHz sine on the left and a 2.5 kHz one on the right. */
std::vector<int16_t> sine(unsigned fs, unsigned frames)
{
    std::vector<int16_t> pcm;

    for(unsigned i = 0; i < frames; i++)
    {
        pcm.push_back((int16_t)std::lround(16000 * std::sin(2 * M_PI * 1000 * i / fs)));
        pcm.push_back((int16_t)std::lround(12000 * std::sin(2 * M_PI * 2500 * i / fs)));
    }

    return pcm;
}

/** White noise of a quarter of full scale, from a linear congruential generator. */
std::vector<int16_t> noise(unsigned frames)
{
    std::vector<int16_t> pcm;
    uint32_t             state = 1;

    for(unsigned i = 0; i < 2 * frames; i++)
    {
        state = state * 1103515245u + 12345u;
        pcm.push_back((int16_t)(((int32_t)((state >> 16) & 0xFFFF) - 32768) >> 2));
    }

    return pcm;
}

/** The signal-to-noise ratio in dB of a channel decoded against its source, at the delay that gives the best, after
 * the first @p skip samples. */
double snr(const std::vector<int16_t> &pcm, unsigned channel, const std::vector<double> &decoded, unsigned skip = 512)
{
    size_t frames = pcm.size() / 2;
    double best   = -1000;

    for(unsigned delay = 0; delay < 400; delay++)
    {
        double signal = 0, error = 0;

        for(size_t i = skip; i + delay < decoded.size() && i < frames; i++)
        {
            double s = pcm[2 * i + channel], e = decoded[i + delay] - s;

            signal += s * s;
            error += e * e;
        }

        if(error > 0) best = std::max(best, 10 * std::log10(signal / error));
    }

    return best;
}

std::vector<uint8_t> load(const char *name)
{
    std::ifstream in(std::string(BTAUDIO_DATA) + "/" + name, std::ios::binary);

    return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {});
}

sbc_config config(uint8_t frequency, uint8_t mode, uint8_t bitpool, uint8_t blocks = 16, uint8_t subbands = 8,
                  uint8_t allocation = SBC_ALLOCATION_LOUDNESS)
{ return sbc_config{frequency, blocks, mode, allocation, subbands, bitpool, 0}; }

/** Encodes @p pcm whole with @p cfg, the last frame padded with silence. */
std::vector<uint8_t> encode(const sbc_config &cfg, std::vector<int16_t> pcm)
{
    sbc_encoder encoder;

    EXPECT_TRUE(sbc_encoder_init(&encoder, &cfg));

    unsigned samples = sbc_frame_samples(&cfg);

    pcm.resize((pcm.size() / 2 + samples - 1) / samples * samples * 2, 0);

    std::vector<uint8_t> out;
    uint8_t              frame[SBC_FRAME_MAX];

    for(size_t at = 0; at < pcm.size(); at += 2 * samples)
    {
        size_t length = sbc_encode(&encoder, &pcm[at], frame, sizeof(frame));

        EXPECT_EQ(length, sbc_frame_length(&cfg));
        out.insert(out.end(), frame, frame + length);
    }

    return out;
}

/** Encodes, decodes, and gives each channel's signal-to-noise ratio. */
std::pair<double, double> round_trip(const sbc_config &cfg, const std::vector<int16_t> &pcm)
{
    Decoder decoder;

    decoder.decode(encode(cfg, pcm));
    EXPECT_FALSE(decoder.broken);
    EXPECT_EQ(decoder.crc_errors, 0u);

    return {snr(pcm, 0, decoder.left), snr(pcm, 1, decoder.right)};
}

// ---- Tests ------------------------------------------------------------------------------------------------------

TEST(Sbc, FrameLengthsAndBitRatesOfTable47)
{
    // A2DP's recommended settings: 16 blocks, 8 subbands, loudness.
    struct
    {
        uint8_t  frequency, mode, bitpool;
        size_t   length;
        unsigned kbps;
    } rows[] = {
        {SBC_FREQ_44100,         SBC_MODE_MONO, 19,  46, 127},
        {SBC_FREQ_48000,         SBC_MODE_MONO, 18,  44, 132},
        {SBC_FREQ_44100, SBC_MODE_JOINT_STEREO, 35,  83, 229},
        {SBC_FREQ_48000, SBC_MODE_JOINT_STEREO, 33,  79, 237},
        {SBC_FREQ_44100,         SBC_MODE_MONO, 31,  70, 193},
        {SBC_FREQ_48000,         SBC_MODE_MONO, 29,  66, 198},
        {SBC_FREQ_44100, SBC_MODE_JOINT_STEREO, 53, 119, 328},
        {SBC_FREQ_48000, SBC_MODE_JOINT_STEREO, 51, 115, 345},
    };

    for(const auto &row : rows)
    {
        sbc_config cfg = config(row.frequency, row.mode, row.bitpool);

        EXPECT_EQ(sbc_frame_length(&cfg), row.length);
        EXPECT_EQ((sbc_bit_rate(&cfg) + 500) / 1000, row.kbps);  // The table rounds them.
    }
}

TEST(Sbc, ConfigurationsAllowed)
{
    sbc_config cfg = config(SBC_FREQ_48000, SBC_MODE_JOINT_STEREO, 53);

    EXPECT_TRUE(sbc_config_valid(&cfg));
    cfg.bitpool = 1;
    EXPECT_FALSE(sbc_config_valid(&cfg));
    cfg.bitpool = 250;
    EXPECT_TRUE(sbc_config_valid(&cfg));
    cfg.bitpool = 251;
    EXPECT_FALSE(sbc_config_valid(&cfg));

    // One channel: 16 times the subbands; two: 32 times.
    cfg = config(SBC_FREQ_48000, SBC_MODE_MONO, 128);
    EXPECT_TRUE(sbc_config_valid(&cfg));
    cfg.bitpool = 129;
    EXPECT_FALSE(sbc_config_valid(&cfg));
    cfg = config(SBC_FREQ_48000, SBC_MODE_DUAL_CHANNEL, 64, 16, 4);
    EXPECT_TRUE(sbc_config_valid(&cfg));
    cfg.bitpool = 65;
    EXPECT_FALSE(sbc_config_valid(&cfg));
    cfg = config(SBC_FREQ_48000, SBC_MODE_STEREO, 129, 16, 4);
    EXPECT_FALSE(sbc_config_valid(&cfg));

    cfg = config(SBC_FREQ_48000, SBC_MODE_STEREO, 32, 10);
    EXPECT_FALSE(sbc_config_valid(&cfg));
    cfg = config(SBC_FREQ_48000, SBC_MODE_STEREO, 32, 16, 6);
    EXPECT_FALSE(sbc_config_valid(&cfg));
    EXPECT_EQ(sbc_frame_length(&cfg), 0u);

    sbc_encoder encoder;

    cfg = config(SBC_FREQ_48000, SBC_MODE_MONO, 32);
    ASSERT_TRUE(sbc_encoder_init(&encoder, &cfg));
    EXPECT_TRUE(sbc_encoder_set_bitpool(&encoder, 18));
    EXPECT_FALSE(sbc_encoder_set_bitpool(&encoder, 200));
    EXPECT_EQ(encoder.config.bitpool, 18);
}

TEST(Sbc, CrcOfFfmpegFrames)
{
    // FFmpeg's frames carry right CRCs: the encoder's function must give them.
    for(const char *name : {"sine44.sbc", "noise48.sbc", "mono32.sbc"})
    {
        std::vector<uint8_t> stream = load(name);
        size_t               frames = 0;

        ASSERT_FALSE(stream.empty()) << name;

        Decoder decoder;

        decoder.decode(stream);
        EXPECT_FALSE(decoder.broken) << name;
        EXPECT_EQ(decoder.crc_errors, 0u) << name;

        for(size_t at = 0; at < stream.size(); frames++)
        {
            const Header &h       = decoder.headers.at(frames);
            size_t        covered = (h.mode == 3 ? h.subbands : 0) + 4 * h.subbands * h.channels;
            uint8_t       bits[16];

            bits[0] = stream[at + 1];
            bits[1] = stream[at + 2];

            for(size_t i = 0; i < (covered + 7) / 8; i++) bits[2 + i] = stream[at + 4 + i];

            EXPECT_EQ(sbc_crc8(bits, 16 + covered), stream[at + 3]) << name << " frame " << frames;
            at += h.length;
        }
    }
}

TEST(Sbc, TheTestDecoderDecodesFfmpegFrames)
{
    std::vector<int16_t> sine44 = sine(44100, 8820), noise48 = noise(9600), sine32 = sine(32000, 6400);
    Decoder              a, b, c;

    a.decode(load("sine44.sbc"));
    b.decode(load("noise48.sbc"));
    c.decode(load("mono32.sbc"));

    ASSERT_FALSE(a.headers.empty());
    EXPECT_EQ(a.headers[0].frequency, (unsigned)SBC_FREQ_44100);
    EXPECT_EQ(a.headers[0].bitpool, 54u);
    EXPECT_EQ(c.headers[0].subbands, 4u);
    EXPECT_EQ(c.headers[0].mode, (unsigned)SBC_MODE_MONO);

    double snr_a0 = snr(sine44, 0, a.left), snr_a1 = snr(sine44, 1, a.right);
    double snr_b0 = snr(noise48, 0, b.left), snr_b1 = snr(noise48, 1, b.right);

    // Mono of the sine's mean.
    std::vector<int16_t> mono;

    for(size_t i = 0; i < sine32.size(); i += 2)
    {
        int16_t m = (int16_t)((sine32[i] + sine32[i + 1]) / 2);

        mono.push_back(m);
        mono.push_back(m);
    }

    double snr_c = snr(mono, 0, c.left);

    std::printf("FFmpeg's frames: sine 44.1 kHz %.1f/%.1f dB, noise 48 kHz %.1f/%.1f dB, mono 4 subbands %.1f dB\n",
                snr_a0, snr_a1, snr_b0, snr_b1, snr_c);
    EXPECT_GT(snr_a0, 60);
    EXPECT_GT(snr_a1, 60);
    EXPECT_GT(snr_b0, 9);
    EXPECT_GT(snr_b1, 9);
    EXPECT_GT(snr_c, 40);
}

TEST(Sbc, EncodedFramesHeaders)
{
    sbc_config  cfg = config(SBC_FREQ_48000, SBC_MODE_JOINT_STEREO, 51);
    sbc_encoder encoder;
    uint8_t     frame[SBC_FRAME_MAX];

    ASSERT_TRUE(sbc_encoder_init(&encoder, &cfg));

    std::vector<int16_t> pcm = sine(48000, 128);

    EXPECT_EQ(sbc_encode(&encoder, pcm.data(), frame, 114), 0u);  // One byte short.
    ASSERT_EQ(sbc_encode(&encoder, pcm.data(), frame, sizeof(frame)), 115u);
    EXPECT_EQ(frame[0], 0x9C);
    EXPECT_EQ(frame[1], 0xFD);  // 48 kHz, 16 blocks, joint stereo, loudness, 8 subbands.
    EXPECT_EQ(frame[2], 51);
    EXPECT_EQ(frame[4] & 1, 0);  // The last subband's join bit.

    // Every mode, block count, subband count and allocation, at the smallest and largest bitpools.
    for(uint8_t mode = 0; mode < 4; mode++)
        for(uint8_t blocks = 4; blocks <= 16; blocks += 4)
            for(uint8_t subbands = 4; subbands <= 8; subbands += 4)
                for(uint8_t allocation = 0; allocation < 2; allocation++)
                {
                    uint8_t largest = (uint8_t)std::min(250, (mode < 2 ? 16 : 32) * subbands);

                    for(uint8_t bitpool : {(uint8_t)2, (uint8_t)19, largest})
                    {
                        sbc_config c = config(SBC_FREQ_44100, mode, bitpool, blocks, subbands, allocation);
                        Decoder    decoder;

                        decoder.decode(encode(c, sine(44100, 512)));
                        ASSERT_FALSE(decoder.headers.empty());
                        EXPECT_FALSE(decoder.broken);
                        EXPECT_EQ(decoder.crc_errors, 0u);

                        const Header &h = decoder.headers[0];

                        EXPECT_EQ(h.frequency, (unsigned)SBC_FREQ_44100);
                        EXPECT_EQ(h.blocks, blocks);
                        EXPECT_EQ(h.mode, mode);
                        EXPECT_EQ(h.allocation, allocation);
                        EXPECT_EQ(h.subbands, subbands);
                        EXPECT_EQ(h.bitpool, bitpool);
                        EXPECT_EQ(h.length, sbc_frame_length(&c));
                    }
                }
}

TEST(Sbc, SignalToNoiseOfTheCommonConfigurations)
{
    // 16 blocks, 8 subbands, loudness, joint stereo: A2DP's middle and high quality bitpools.
    struct
    {
        uint8_t frequency, bitpool;
        double  sine, noise;  ///< The least signal-to-noise ratio each must reach, in dB.
    } rows[] = {
        {SBC_FREQ_44100, 35, 55,  4},
        {SBC_FREQ_44100, 53, 60, 10},
        {SBC_FREQ_48000, 35, 55,  4},
        {SBC_FREQ_48000, 53, 60, 10},
    };

    for(const auto &row : rows)
    {
        unsigned             fs   = sbc_frequency_hz(row.frequency);
        sbc_config           cfg  = config(row.frequency, SBC_MODE_JOINT_STEREO, row.bitpool);
        std::vector<int16_t> tone = sine(fs, fs / 5), hiss = noise(fs / 5);
        auto                 a = round_trip(cfg, tone), b = round_trip(cfg, hiss);

        std::printf("%u Hz joint stereo bitpool %u: sine %.1f/%.1f dB, noise %.1f/%.1f dB\n", fs, row.bitpool, a.first,
                    a.second, b.first, b.second);
        EXPECT_GT(a.first, row.sine);
        EXPECT_GT(a.second, row.sine);
        EXPECT_GT(b.first, row.noise);
        EXPECT_GT(b.second, row.noise);
    }
}

TEST(Sbc, SignalToNoiseOfTheOtherModes)
{
    std::vector<int16_t> tone = sine(44100, 8820);

    // Stereo, dual channel, four subbands, fewer blocks and SNR allocation.
    struct
    {
        sbc_config cfg;
        double     least;
    } rows[] = {
        {config(SBC_FREQ_44100, SBC_MODE_STEREO, 53), 60},
        {config(SBC_FREQ_44100, SBC_MODE_DUAL_CHANNEL, 32), 55},
        {config(SBC_FREQ_44100, SBC_MODE_JOINT_STEREO, 30, 8, 4), 55},
        {config(SBC_FREQ_44100, SBC_MODE_STEREO, 60, 4, 8, SBC_ALLOCATION_SNR), 55},
        {config(SBC_FREQ_44100, SBC_MODE_DUAL_CHANNEL, 40, 12, 4, SBC_ALLOCATION_SNR), 55},
    };

    for(const auto &row : rows)
    {
        auto r = round_trip(row.cfg, tone);

        EXPECT_GT(r.first, row.least) << (int)row.cfg.mode << " " << (int)row.cfg.subbands;
        EXPECT_GT(r.second, row.least) << (int)row.cfg.mode << " " << (int)row.cfg.subbands;
    }

    // Mono codes the mean of the channels.
    std::vector<int16_t> mean;

    for(size_t i = 0; i < tone.size(); i += 2)
    {
        int16_t m = (int16_t)((tone[i] + tone[i + 1]) >> 1);

        mean.push_back(m);
        mean.push_back(m);
    }

    Decoder decoder;

    decoder.decode(encode(config(SBC_FREQ_44100, SBC_MODE_MONO, 31), tone));
    EXPECT_GT(snr(mean, 0, decoder.left), 55);
}

TEST(Sbc, EncoderSpeed)
{
    // A driver's budget: 48 kHz stereo at bitpool 53 is 375 frames a second.
    sbc_config           cfg = config(SBC_FREQ_48000, SBC_MODE_JOINT_STEREO, 53);
    sbc_encoder          encoder;
    std::vector<int16_t> hiss = noise(128 * 1000);
    uint8_t              frame[SBC_FRAME_MAX];

    ASSERT_TRUE(sbc_encoder_init(&encoder, &cfg));

    auto start = std::chrono::steady_clock::now();

    for(unsigned i = 0; i < 1000; i++) ASSERT_EQ(sbc_encode(&encoder, &hiss[i * 256], frame, sizeof(frame)), 119u);

    double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();

    std::printf("SBC encoder: %.0f frames a second (48 kHz joint stereo, bitpool 53)\n", 1000 / seconds);
    EXPECT_GT(1000 / seconds, 375 * 10);
}

// ---- mSBC -------------------------------------------------------------------------------------------------------

/** The tones FFmpeg's mSBC frames were made of, made again as stereo with the same samples on both sides. */
std::vector<int16_t> tones16(unsigned frames)
{
    std::vector<int16_t> pcm;

    for(unsigned i = 0; i < frames; i++)
    {
        auto sample = (int16_t)std::lround(12000 * std::sin(2 * M_PI * 1000 * i / 16000.0) +
                                           6000 * std::sin(2 * M_PI * 3000 * i / 16000.0));

        pcm.push_back(sample);
        pcm.push_back(sample);
    }

    return pcm;
}

/** msbc.c's decoder over a stream of bare frames, given H2 headers, as stereo for snr(). */
std::vector<double> decode_integer(const std::vector<uint8_t> &frames)
{
    msbc_decoder        decoder;
    std::vector<double> out;

    msbc_decoder_init(&decoder);

    for(size_t at = 0, n = 0; at + MSBC_FRAME_LENGTH <= frames.size(); at += MSBC_FRAME_LENGTH, n++)
    {
        uint8_t packet[MSBC_PACKET] = {MSBC_H2_FIRST, msbc_h2((unsigned)n)};
        int16_t pcm[MSBC_SAMPLES];

        std::copy(&frames[at], &frames[at] + MSBC_FRAME_LENGTH, packet + 2);
        EXPECT_EQ(msbc_receive(&decoder, packet, sizeof(packet), pcm, MSBC_SAMPLES), (size_t)MSBC_SAMPLES);
        out.insert(out.end(), pcm, pcm + MSBC_SAMPLES);
    }

    EXPECT_EQ(decoder.concealed, 0u);
    return out;
}

/** The signal-to-noise ratio of one decoding against another, sample for sample. */
double agreement(const std::vector<double> &a, const std::vector<double> &b)
{
    double signal = 0, error = 0;

    for(size_t i = 0; i < std::min(a.size(), b.size()); i++)
    {
        signal += a[i] * a[i];
        error += (a[i] - b[i]) * (a[i] - b[i]);
    }

    return error > 0 ? 10 * std::log10(signal / error) : 1000;
}

TEST(Msbc, SettingsAndFrameLength)
{
    sbc_config cfg = sbc_msbc_config();

    EXPECT_TRUE(sbc_config_valid(&cfg));
    EXPECT_EQ(sbc_frame_length(&cfg), (size_t)MSBC_FRAME_LENGTH);
    EXPECT_EQ(sbc_frame_samples(&cfg), (unsigned)MSBC_SAMPLES);
    EXPECT_EQ(sbc_bit_rate(&cfg), 60800u);

    // Its settings are fixed, and 15 blocks are mSBC's alone.
    cfg.bitpool = 27;
    EXPECT_FALSE(sbc_config_valid(&cfg));
    cfg      = sbc_msbc_config();
    cfg.msbc = 0;
    EXPECT_FALSE(sbc_config_valid(&cfg));
}

TEST(Msbc, FfmpegFramesDecode)
{
    std::vector<uint8_t> stream = load("tone16.msbc");
    Decoder              decoder;

    ASSERT_EQ(stream.size(), 66u * MSBC_FRAME_LENGTH);
    decoder.decode(stream);
    EXPECT_FALSE(decoder.broken);
    EXPECT_EQ(decoder.crc_errors, 0u);
    ASSERT_EQ(decoder.headers.size(), 66u);
    EXPECT_EQ(decoder.headers[0].length, (size_t)MSBC_FRAME_LENGTH);

    std::vector<int16_t> pcm = tones16(66 * MSBC_SAMPLES);
    double               db  = snr(pcm, 0, decoder.left);

    std::printf("FFmpeg's mSBC frames, decoded in floating point: %.1f dB\n", db);
    EXPECT_GT(db, 25);

    // msbc.c's decoder, in integers, gives what the floating point one gives.
    std::vector<double> integer = decode_integer(stream);
    double              same    = agreement(decoder.left, integer);

    std::printf("FFmpeg's mSBC frames: msbc.c's decoder against floating point: %.1f dB, against the source: "
                "%.1f dB\n",
                same, snr(pcm, 0, integer));
    EXPECT_GT(same, 60);
}

TEST(Msbc, EncoderMakesFfmpegsFrames)
{
    // Both follow the specification's encoder to the letter: of these tones, they make the same bytes.
    std::vector<uint8_t> stream = load("tone16.msbc");
    std::vector<int16_t> pcm    = tones16(66 * MSBC_SAMPLES);
    msbc_encoder         encoder;
    size_t               differ = 0;

    msbc_encoder_init(&encoder);
    ASSERT_EQ(stream.size(), 66u * MSBC_FRAME_LENGTH);

    for(unsigned n = 0; n < 66; n++)
    {
        uint8_t packet[MSBC_PACKET];

        msbc_encode(&encoder, &pcm[2 * n * MSBC_SAMPLES], packet);

        for(unsigned i = 0; i < MSBC_FRAME_LENGTH; i++) differ += packet[2 + i] != stream[n * MSBC_FRAME_LENGTH + i];
    }

    EXPECT_EQ(differ, 0u);
}

TEST(Msbc, EncoderPacketsDecode)
{
    std::vector<int16_t> pcm = tones16(200 * MSBC_SAMPLES);
    msbc_encoder         encoder;
    std::vector<uint8_t> frames;

    msbc_encoder_init(&encoder);

    for(unsigned n = 0; n < 200; n++)
    {
        uint8_t packet[MSBC_PACKET];

        msbc_encode(&encoder, &pcm[2 * n * MSBC_SAMPLES], packet);
        ASSERT_EQ(packet[0], 0x01);
        ASSERT_EQ(packet[1], msbc_h2(n));
        ASSERT_EQ(packet[2], MSBC_SYNCWORD);
        ASSERT_EQ(packet[3], 0);
        ASSERT_EQ(packet[4], 0);
        ASSERT_EQ(packet[MSBC_PACKET - 1], 0);
        frames.insert(frames.end(), packet + 2, packet + 2 + MSBC_FRAME_LENGTH);
    }

    Decoder decoder;

    decoder.decode(frames);
    EXPECT_FALSE(decoder.broken);
    EXPECT_EQ(decoder.crc_errors, 0u);

    std::vector<double> integer = decode_integer(frames);
    double              db = snr(pcm, 0, decoder.left), same = agreement(decoder.left, integer);

    std::printf("mSBC encoder: %.1f dB in floating point, msbc.c's decoder %.1f dB, the two agreeing at %.1f dB\n", db,
                snr(pcm, 0, integer), same);
    EXPECT_GT(db, 25);
    EXPECT_GT(same, 60);
}

}  // namespace