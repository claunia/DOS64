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
 * @file lc3_tests.cpp
 * @brief Unit tests for LE Audio's codec in BTAUDIO.SYS: liblc3 as the driver builds it, without LC3plus, encoding and
 * decoding at Basic Audio Profile's settings, measured by the signal-to-noise ratio of the round trip, and the driver's
 * own <math.h> functions that liblc3 calls (D386).
 */

#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include <lc3.h>

// The driver's math functions, under other names, so that they do not take the place of the C library's.
#define fabsf  driver_fabsf
#define sqrtf  driver_sqrtf
#define fmaxf  driver_fmaxf
#define fminf  driver_fminf
#define truncf driver_truncf
#define floorf driver_floorf
extern "C"
{
#include "lc3math.c"
}
#undef fabsf
#undef sqrtf
#undef fmaxf
#undef fminf
#undef truncf
#undef floorf

namespace
{
/** Two tones, as music has more than one. */
std::vector<int16_t> tones(int rate, size_t count, double frequency)
{
    std::vector<int16_t> pcm(count);

    for(size_t i = 0; i < count; i++)
        pcm[i] = (int16_t)(8000 * std::sin(2 * M_PI * frequency * (double)i / rate) +
                           4000 * std::sin(2 * M_PI * frequency * 2.37 * (double)i / rate));

    return pcm;
}

/**
 * Encodes @p frames frames of a stream at @p rate, @p bytes a frame, and decodes them at @p pcm_rate: the decoded
 * samples' signal-to-noise ratio against the input, in dB, after the codec's delay, the first and last frames left
 * out. The input is made at @p pcm_rate too, below the stream's half rate.
 */
double round_trip(int duration_us, int rate, int bytes, double frequency, int pcm_rate = 0)
{
    if(!pcm_rate) pcm_rate = rate;

    const int frames     = 200;
    int       in_samples = lc3_frame_samples(duration_us, rate), out_samples = lc3_frame_samples(duration_us, pcm_rate);

    EXPECT_GT(in_samples, 0);
    EXPECT_GT(out_samples, 0);

    std::vector<uint8_t> encoder_memory(lc3_encoder_size(duration_us, rate));
    std::vector<uint8_t> decoder_memory(lc3_decoder_size(duration_us, pcm_rate));
    lc3_encoder_t        encoder = lc3_setup_encoder(duration_us, rate, 0, encoder_memory.data());
    lc3_decoder_t        decoder = lc3_setup_decoder(duration_us, rate, pcm_rate, decoder_memory.data());

    EXPECT_NE(encoder, nullptr);
    EXPECT_NE(decoder, nullptr);

    if(!encoder || !decoder) return 0;

    std::vector<int16_t> in = tones(rate, (size_t)in_samples * frames, frequency);
    std::vector<int16_t> out((size_t)out_samples * frames);
    uint8_t              frame[400];

    for(int f = 0; f < frames; f++)
    {
        EXPECT_EQ(lc3_encode(encoder, LC3_PCM_FORMAT_S16, &in[(size_t)f * in_samples], 1, bytes, frame), 0);
        EXPECT_EQ(lc3_decode(decoder, frame, bytes, LC3_PCM_FORMAT_S16, &out[(size_t)f * out_samples], 1), 0);
    }

    // At the PCM's rate: the input again, resampled by the decoder when the rates differ.
    std::vector<int16_t> reference = pcm_rate == rate ? in : tones(pcm_rate, out.size(), frequency);
    int                  delay     = lc3_delay_samples(duration_us, pcm_rate);
    double               best      = -100;

    // The codec's delay, give or take the decoder's resampling filter.
    for(int d = delay - 8; d <= delay + 8; d++)
    {
        double signal = 0, noise = 0;

        for(size_t i = (size_t)out_samples * 10; i + d < (size_t)out_samples * (frames - 2); i++)
        {
            double x = reference[i], y = out[i + d];

            signal += x * x;
            noise += (x - y) * (x - y);
        }

        best = std::max(best, 10 * std::log10(signal / noise));
    }

    return best;
}
}  // namespace

// The output's settings of the Basic Audio Profile, at 48 kHz. At its lowest rates LC3 fills the bands it has no bits
// for with noise, which a listener does not hear but the ratio counts.
TEST(lc3, Encodes48kHzAt10ms) { EXPECT_GT(round_trip(10000, 48000, 120, 1000), 60.0); }

TEST(lc3, Encodes48kHzAt10msAtEveryRate)
{
    EXPECT_GT(round_trip(10000, 48000, 100, 1000), 15.0);
    EXPECT_GT(round_trip(10000, 48000, 155, 1000), 65.0);
}

TEST(lc3, Encodes48kHzAt7_5ms)
{
    EXPECT_GT(round_trip(7500, 48000, 75, 1000), 15.0);
    EXPECT_GT(round_trip(7500, 48000, 90, 1000), 55.0);
    EXPECT_GT(round_trip(7500, 48000, 117, 1000), 60.0);
}

// The microphone's: 16, 24 and 32 kHz, decoded as they come and at the mixer's 48 kHz, where the decoder's spectrum
// is taken to the higher rate.
TEST(lc3, DecodesTheMicrophonesRates)
{
    EXPECT_GT(round_trip(10000, 16000, 40, 440), 35.0);
    EXPECT_GT(round_trip(10000, 24000, 60, 440), 50.0);
    EXPECT_GT(round_trip(10000, 32000, 80, 440), 55.0);
    EXPECT_GT(round_trip(7500, 16000, 30, 440), 35.0);
    EXPECT_GT(round_trip(7500, 24000, 45, 440), 45.0);
    EXPECT_GT(round_trip(7500, 32000, 60, 440), 50.0);
}

TEST(lc3, DecodesToTheMixersRate)
{
    EXPECT_GT(round_trip(10000, 16000, 40, 440, 48000), 35.0);
    EXPECT_GT(round_trip(10000, 24000, 60, 440, 48000), 25.0);
    EXPECT_GT(round_trip(10000, 32000, 80, 440, 48000), 30.0);
}

TEST(lc3, FrameSizesAreBasicAudioProfiles)
{
    EXPECT_EQ(lc3_frame_samples(10000, 48000), 480);
    EXPECT_EQ(lc3_frame_samples(7500, 48000), 360);
    EXPECT_EQ(lc3_frame_samples(10000, 16000), 160);
    EXPECT_EQ(lc3_frame_bytes(10000, 96000), 120);
    EXPECT_EQ(lc3_frame_bytes(7500, 96000), 90);
}

TEST(lc3, ConcealsALostFrame)
{
    const int            samples = lc3_frame_samples(10000, 48000);
    std::vector<uint8_t> memory(lc3_decoder_size(10000, 48000));
    lc3_decoder_t        decoder = lc3_setup_decoder(10000, 48000, 0, memory.data());
    std::vector<int16_t> out(samples);

    // A frame that never came is decoded from nothing: the decoder conceals it, returning 1.
    ASSERT_NE(decoder, nullptr);
    EXPECT_EQ(lc3_decode(decoder, nullptr, 0, LC3_PCM_FORMAT_S16, out.data(), 1), 1);
}

TEST(lc3, RefusesWhatIsNoLC3)
{
    EXPECT_LT(lc3_frame_samples(5000, 48000), 0);
    EXPECT_LT(lc3_frame_samples(10000, 44000), 0);
    EXPECT_EQ(lc3_setup_encoder(10000, 11025, 0, nullptr), nullptr);
}

TEST(lc3, DriversMathFunctions)
{
    EXPECT_EQ(driver_fabsf(-2.5f), 2.5f);
    EXPECT_EQ(driver_sqrtf(16.0f), 4.0f);
    EXPECT_EQ(driver_fmaxf(1.0f, 2.0f), 2.0f);
    EXPECT_EQ(driver_fminf(1.0f, 2.0f), 1.0f);
    EXPECT_EQ(driver_fmaxf(NAN, 2.0f), 2.0f);
    EXPECT_EQ(driver_fminf(3.0f, NAN), 3.0f);

    const float cases[] = {0.0f,   -0.0f, 0.5f,   -0.5f,      1.0f,        -1.0f,    1.5f,      -1.5f,    2.75f,
                           -2.75f, 1e10f, -1e10f, 8388607.5f, -8388607.5f, 123.999f, -123.999f, INFINITY, -INFINITY};

    for(float x : cases)
    {
        EXPECT_EQ(driver_truncf(x), std::trunc(x)) << x;
        EXPECT_EQ(driver_floorf(x), std::floor(x)) << x;
        EXPECT_EQ(std::signbit(driver_truncf(x)), std::signbit(std::trunc(x))) << x;
    }

    EXPECT_TRUE(std::isnan(driver_truncf(NAN)));
    EXPECT_TRUE(std::isnan(driver_floorf(NAN)));
}