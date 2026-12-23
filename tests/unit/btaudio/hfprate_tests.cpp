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
 * @file hfprate_tests.cpp
 * @brief Unit tests for BTAUDIO.SYS's halving and doubling of the Hands-Free Profile's rates, from its own hfprate.c
 * (D384): tones through, what lies above 4 kHz kept out; and the microphone's bytes made samples on the right byte.
 */

#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <vector>

#include "hfprate.h"

namespace
{

std::vector<int16_t> tone(double hz, unsigned rate, size_t count, double amplitude = 16000)
{
    std::vector<int16_t> out;

    for(size_t i = 0; i < count; i++)
        out.push_back((int16_t)std::lround(amplitude * std::sin(2 * M_PI * hz * i / rate)));

    return out;
}

std::vector<int16_t> stereo(const std::vector<int16_t> &mono)
{
    std::vector<int16_t> out;

    for(int16_t s : mono)
    {
        out.push_back(s);
        out.push_back(s);
    }

    return out;
}

/** The output's ratio to its error against @p expected, at the delay that gives the best, past the filter's start. */
double snr(const std::vector<int16_t> &expected, const std::vector<int16_t> &got)
{
    double best = -1000;

    for(size_t delay = 0; delay < 64; delay++)
    {
        double signal = 0, error = 0;

        for(size_t i = 64; i + delay < got.size() && i < expected.size(); i++)
        {
            double e = got[i + delay] - expected[i];

            signal += (double)expected[i] * expected[i];
            error += e * e;
        }

        if(error > 0) best = std::max(best, 10 * std::log10(signal / error));
    }

    return best;
}

double level(const std::vector<int16_t> &pcm, double reference)
{
    double sum = 0;

    for(size_t i = 64; i < pcm.size(); i++) sum += (double)pcm[i] * pcm[i];

    return 10 * std::log10(sum / (pcm.size() - 64) / (reference * reference / 2));
}

TEST(HfpRate, HalvesTonesBelow4kHz)
{
    for(double hz : {300.0, 1000.0, 3000.0})
    {
        hfp_rate             rate;
        std::vector<int16_t> in = stereo(tone(hz, 16000, 3200)), out(1600);

        hfp_rate_init(&rate);
        ASSERT_EQ(hfp_rate_down(&rate, in.data(), 3200, out.data()), 1600u);

        double db = snr(tone(hz, 8000, 1600), out);

        std::printf("16 to 8 kHz, %.0f Hz: %.1f dB\n", hz, db);
        EXPECT_GT(db, 40) << hz;
    }
}

TEST(HfpRate, KeepsOutWhatHalvingWouldFold)
{
    // 6 kHz would come back at 2 kHz.
    hfp_rate             rate;
    std::vector<int16_t> in = stereo(tone(6000, 16000, 3200)), out(1600);

    hfp_rate_init(&rate);
    hfp_rate_down(&rate, in.data(), 3200, out.data());

    double db = level(out, 16000);

    std::printf("16 to 8 kHz, 6 kHz: %.1f dB\n", db);
    EXPECT_LT(db, -50);
}

TEST(HfpRate, PiecesGiveWhatTheWholeGives)
{
    std::vector<int16_t> in = stereo(tone(1000, 16000, 999)), whole(500), pieces;
    hfp_rate             a, b;

    hfp_rate_init(&a);
    hfp_rate_init(&b);

    size_t count = hfp_rate_down(&a, in.data(), 999, whole.data());

    EXPECT_EQ(count, 499u);  // One sample waits for its pair.

    for(size_t i = 0; i < 999; i += 7)
    {
        int16_t out[8];
        size_t  got = hfp_rate_down(&b, &in[2 * i], std::min<size_t>(7, 999 - i), out);

        pieces.insert(pieces.end(), out, out + got);
    }

    whole.resize(count);
    EXPECT_EQ(pieces, whole);
}

TEST(HfpRate, DoublesTonesWithoutImages)
{
    // 3 kHz at 8 kHz has its image at 5 kHz once doubled: the filter keeps it out.
    for(double hz : {300.0, 1000.0, 3000.0})
    {
        hfp_rate             rate;
        std::vector<int16_t> in = tone(hz, 8000, 1600), out(3200);

        hfp_rate_init(&rate);
        ASSERT_EQ(hfp_rate_up(&rate, in.data(), 1600, out.data()), 3200u);

        double db = snr(tone(hz, 16000, 3200), out);

        std::printf("8 to 16 kHz, %.0f Hz: %.1f dB\n", hz, db);
        EXPECT_GT(db, 40) << hz;
    }
}

/** @p pcm as the controller's bytes, little-endian, after @p stray bytes of another sample. */
std::vector<uint8_t> bytes(const std::vector<int16_t> &pcm, size_t stray)
{
    std::vector<uint8_t> out(stray, 0x5A);

    for(int16_t s : pcm)
    {
        out.push_back((uint8_t)s);
        out.push_back((uint8_t)((uint16_t)s >> 8));
    }

    return out;
}

/** The samples of @p stream given in SCO packets of the sizes in @p sizes, in turn. */
std::vector<int16_t> take(const std::vector<uint8_t> &stream, std::vector<size_t> sizes, hfp_voice_in *in)
{
    std::vector<int16_t> out;
    size_t               turn = 0;

    for(size_t at = 0; at < stream.size(); turn++)
    {
        size_t  n = std::min(sizes[turn % sizes.size()], stream.size() - at);
        int16_t got[200];
        size_t  count = hfp_voice_in_take(in, &stream[at], n, got);

        EXPECT_LE(count, n / 2 + 1);
        out.insert(out.end(), got, got + count);
        at += n;
    }

    return out;
}

TEST(HfpVoiceIn, TakesPacketsOnTheirEvenBytes)
{
    std::vector<int16_t> pcm = tone(400, 8000, 4000, 8000);
    hfp_voice_in         in;

    hfp_voice_in_init(&in);
    EXPECT_EQ(take(bytes(pcm, 0), {48}, &in), pcm);
    EXPECT_EQ(in.phase, 0);
}

TEST(HfpVoiceIn, FindsSamplesStartedOnTheOddByte)
{
    // The CSR8510's microphone: every 48-byte packet starts with the last byte of a sample. Paired on the packets'
    // bytes, it was a constant roar at full scale; the doubled stream must be the tone, bounded, within 20 ms.
    std::vector<int16_t> pcm = tone(400, 8000, 4000, 8000);
    hfp_voice_in         in;

    hfp_voice_in_init(&in);

    std::vector<int16_t> got = take(bytes(pcm, 1), {48}, &in);

    EXPECT_EQ(in.phase, 1);
    ASSERT_GE(got.size(), 3900u);

    size_t start = HFPRATE_WINDOW;

    EXPECT_LE(start, 160u);  // 20 ms at 8 kHz.

    // Past the window that found it, the samples are the tone's.
    for(size_t i = start; i < 3900; i++) ASSERT_EQ(got[i], pcm[i]) << i;

    hfp_rate             rate;
    std::vector<int16_t> part(got.begin() + (long)start, got.begin() + 3900), wide(2 * part.size());

    hfp_rate_init(&rate);
    hfp_rate_up(&rate, part.data(), part.size(), wide.data());

    for(int16_t s : wide) ASSERT_LE(std::abs((int)s), 8300);

    double db = snr(tone(400, 16000, wide.size(), 8000), wide);

    std::printf("the microphone on the odd byte, 400 Hz doubled: %.1f dB\n", db);
    EXPECT_GT(db, 40);
}

TEST(HfpVoiceIn, KeepsSilenceSilent)
{
    std::vector<int16_t> pcm(4000, 0);
    hfp_voice_in         in;

    hfp_voice_in_init(&in);

    for(int16_t s : take(bytes(pcm, 0), {48}, &in)) ASSERT_EQ(s, 0);
}

TEST(HfpVoiceIn, JoinsPacketsOfOddSizes)
{
    // A sample cut between packets is put together, and the pairing stays.
    std::vector<int16_t> pcm = tone(1000, 8000, 4000, 12000);
    hfp_voice_in         in;

    hfp_voice_in_init(&in);
    EXPECT_EQ(take(bytes(pcm, 0), {47, 49, 1, 3, 60}, &in), pcm);
    EXPECT_EQ(in.phase, 0);
}

TEST(HfpVoiceIn, KeepsALoudHighToneOnItsBytes)
{
    // 3.4 kHz near full scale changes most between samples, yet less than pairs of the wrong bytes.
    std::vector<int16_t> pcm = tone(3400, 8000, 4000, 32000);
    hfp_voice_in         in;

    hfp_voice_in_init(&in);
    EXPECT_EQ(take(bytes(pcm, 0), {48}, &in), pcm);
    EXPECT_EQ(in.phase, 0);
}

}  // namespace