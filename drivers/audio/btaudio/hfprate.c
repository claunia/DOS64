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
 * @file hfprate.c
 * @brief The Hands-Free Profile's two rates in BTAUDIO.SYS: 16 kHz halved and 8 kHz doubled (D384).
 *
 * A half-band low-pass filter: every other coefficient but the middle one is zero, so a sample of the lower rate costs
 * 12 products and the middle one. Its coefficients are the ideal half-band's, sin(pi * n / 2) / (pi * n), through a
 * Kaiser window of beta 5.653 (60 dB), in Q15.
 */

#include "hfprate.h"

#define MIDDLE (HFPRATE_TAPS / 2)

/// The coefficients of n = -23 to 0 in Q15; the filter is symmetric, and the even ones but the middle are zero.
static const int32_t half[MIDDLE + 1] = {
    -9, 0, 29, 0, -64, 0, 120, 0, -205, 0, 330, 0, -510, 0, 772, 0, -1169, 0, 1846, 0, -3328, 0, 10381, 16384,
};

void hfp_rate_init(hfp_rate *rate)
{
    for(unsigned i = 0; i < HFPRATE_TAPS; i++) rate->history[i] = 0;

    rate->odd = false;
}

/** Takes a sample at the higher rate into the memory, newest at the end. */
static void push(hfp_rate *rate, int32_t sample)
{
    for(unsigned i = 1; i < HFPRATE_TAPS; i++) rate->history[i - 1] = rate->history[i];

    rate->history[HFPRATE_TAPS - 1] = sample;
}

/** The filter's output at the memory's middle, times @p gain, in whole samples. */
static int16_t filter(const hfp_rate *rate, int32_t gain)
{
    const int32_t *x   = rate->history;
    int64_t        sum = (int64_t)half[MIDDLE] * x[MIDDLE];

    for(unsigned k = 1; k <= MIDDLE; k += 2) sum += (int64_t)half[MIDDLE - k] * (x[MIDDLE - k] + x[MIDDLE + k]);

    sum = (sum * gain + (1 << 14)) >> 15;

    if(sum > 32767) sum = 32767;

    if(sum < -32768) sum = -32768;

    return (int16_t)sum;
}

size_t hfp_rate_down(hfp_rate *rate, const int16_t *pcm, size_t frames, int16_t *out)
{
    size_t written = 0;

    for(size_t i = 0; i < frames; i++)
    {
        push(rate, (pcm[2 * i] + pcm[2 * i + 1]) >> 1);
        rate->odd = !rate->odd;

        if(!rate->odd) out[written++] = filter(rate, 1);
    }

    return written;
}

size_t hfp_rate_up(hfp_rate *rate, const int16_t *in, size_t count, int16_t *out)
{
    // Each sample and a zero after it, filtered at twice the gain for the zeros' lost half.
    for(size_t i = 0; i < count; i++)
    {
        push(rate, in[i]);
        out[2 * i] = filter(rate, 2);
        push(rate, 0);
        out[2 * i + 1] = filter(rate, 2);
    }

    return 2 * count;
}