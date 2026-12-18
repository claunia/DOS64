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
 * @file mixer_tests.cpp
 * @brief Tests of the kernel's audio mixer (kernel/src/audio/mixer.c).
 */

extern "C"
{
#include "audio/mixer.h"
}

#include <gtest/gtest.h>
#include <cstring>
#include <vector>

namespace
{
struct ring
{
    std::vector<uint8_t> bytes;
    audio_ring           r;

    explicit ring(uint32_t size) : bytes(size), r{bytes.data(), size, 0, 0} {}
};

std::vector<int32_t> mix(audio_resampler *res, audio_ring *r, uint32_t frames, uint32_t *made, uint32_t volume = 256)
{
    std::vector<int32_t> sums(2 * frames, 0);

    *made = audio_mix(res, r, sums.data(), frames, volume, volume);
    return sums;
}
}  // namespace

TEST(AudioRing, WrapsAround)
{
    ring    q(8);
    uint8_t in[6] = {1, 2, 3, 4, 5, 6}, out[8];

    EXPECT_EQ(audio_ring_write(&q.r, in, 6), 6u);
    EXPECT_EQ(audio_ring_read(&q.r, out, 4), 4u);
    EXPECT_EQ(audio_ring_write(&q.r, in, 6), 6u);  // 2 left and 6 new: it wraps.
    EXPECT_EQ(audio_ring_free(&q.r), 0u);
    EXPECT_EQ(audio_ring_write(&q.r, in, 1), 0u);
    EXPECT_EQ(audio_ring_read(&q.r, out, 8), 8u);

    const uint8_t expected[8] = {5, 6, 1, 2, 3, 4, 5, 6};

    EXPECT_EQ(memcmp(out, expected, 8), 0);
}

TEST(AudioMixer, SameRateStereoIsCopied)
{
    ring            q(64);
    audio_format    f = {48000, 2, 16};
    audio_resampler res;
    int16_t         in[8] = {100, -100, 200, -200, 300, -300, 400, -400};
    uint32_t        made;

    audio_ring_write(&q.r, in, sizeof(in));
    audio_resampler_init(&res, &f, 48000);

    std::vector<int32_t> sums = mix(&res, &q.r, 8, &made);

    // The last frame waits for the next to interpolate towards.
    ASSERT_EQ(made, 3u);
    EXPECT_EQ(sums[0], 100);
    EXPECT_EQ(sums[1], -100);
    EXPECT_EQ(sums[4], 300);
    EXPECT_EQ(sums[5], -300);
}

TEST(AudioMixer, EightBitMonoIsWidened)
{
    ring            q(64);
    audio_format    f = {8000, 1, 8};
    audio_resampler res;
    uint8_t         in[3] = {128, 255, 0};
    uint32_t        made;

    audio_ring_write(&q.r, in, sizeof(in));
    audio_resampler_init(&res, &f, 8000);

    std::vector<int32_t> sums = mix(&res, &q.r, 4, &made);

    ASSERT_EQ(made, 2u);
    EXPECT_EQ(sums[0], 0);
    EXPECT_EQ(sums[1], 0);
    EXPECT_EQ(sums[2], 127 * 256);
    EXPECT_EQ(sums[3], 127 * 256);
}

TEST(AudioMixer, UpsamplingInterpolates)
{
    ring            q(64);
    audio_format    f = {24000, 1, 16};
    audio_resampler res;
    int16_t         in[3] = {0, 1000, 2000};
    uint32_t        made;

    audio_ring_write(&q.r, in, sizeof(in));
    audio_resampler_init(&res, &f, 48000);

    std::vector<int32_t> sums = mix(&res, &q.r, 8, &made);

    ASSERT_EQ(made, 4u);
    EXPECT_EQ(sums[0], 0);
    EXPECT_EQ(sums[2], 500);
    EXPECT_EQ(sums[4], 1000);
    EXPECT_EQ(sums[6], 1500);
}

TEST(AudioMixer, DownsamplingSkips)
{
    ring            q(256);
    audio_format    f = {96000, 1, 16};
    audio_resampler res;
    int16_t         in[9];
    uint32_t        made;

    for(int i = 0; i < 9; i++) in[i] = (int16_t)(i * 100);

    audio_ring_write(&q.r, in, sizeof(in));
    audio_resampler_init(&res, &f, 48000);

    std::vector<int32_t> sums = mix(&res, &q.r, 8, &made);

    ASSERT_EQ(made, 4u);
    EXPECT_EQ(sums[2], 200);
    EXPECT_EQ(sums[6], 600);
}

TEST(AudioMixer, VolumeMixingAndClipping)
{
    ring                 q1(64), q2(64);
    audio_format         f = {48000, 1, 16};
    audio_resampler      r1, r2;
    int16_t              loud[3] = {30000, 30000, 30000}, other[3] = {10000, 10000, 10000};
    std::vector<int32_t> sums(4, 0);

    audio_ring_write(&q1.r, loud, sizeof(loud));
    audio_ring_write(&q2.r, other, sizeof(other));
    audio_resampler_init(&r1, &f, 48000);
    audio_resampler_init(&r2, &f, 48000);
    audio_mix(&r1, &q1.r, sums.data(), 2, 256, 256);
    audio_mix(&r2, &q2.r, sums.data(), 2, 128, 0);

    EXPECT_EQ(sums[0], 35000);
    EXPECT_EQ(sums[1], 30000);

    int16_t out[4];

    audio_clip(sums.data(), out, 2);
    EXPECT_EQ(out[0], 32767);
    EXPECT_EQ(out[1], 30000);
}

TEST(AudioMixer, RunningDryIsAnUnderrun)
{
    ring            q(64);
    audio_format    f = {48000, 1, 16};
    audio_resampler res;
    int16_t         in[4] = {1, 2, 3, 4};
    uint32_t        made;

    audio_resampler_init(&res, &f, 48000);
    mix(&res, &q.r, 4, &made);
    EXPECT_EQ(res.underruns, 0u);  // Nothing played yet: not an underrun.

    audio_ring_write(&q.r, in, sizeof(in));
    mix(&res, &q.r, 8, &made);
    EXPECT_EQ(made, 3u);
    EXPECT_EQ(res.underruns, 1u);
}

TEST(AudioCapture, DownmixesAndNarrows)
{
    ring            q(64);
    audio_format    f = {24000, 1, 8};
    audio_resampler res;
    int16_t         in[8] = {256, 768, 256, 768, 256, 768, 256, 768};

    audio_capture_init(&res, 48000, &f);
    EXPECT_EQ(audio_capture(&res, in, 4, &q.r), 2u);

    uint8_t out[2];

    ASSERT_EQ(audio_ring_read(&q.r, out, 2), 2u);
    EXPECT_EQ(out[0], 130);  // (256 + 768) / 2 = 512: 512 >> 8 = 2, + 128.
    EXPECT_EQ(out[1], 130);
}