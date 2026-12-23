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
 * @file hfprate.h
 * @brief The Hands-Free Profile's two rates in BTAUDIO.SYS: the mixer device's 16 kHz halved for CVSD's 8 kHz links,
 * and the microphone's 8 kHz doubled (D384).
 *
 * A headset's HFP device of the mixer has one rate, fixed as it registers (D163), before the codec is agreed: it is
 * mSBC's 16 kHz, and a CVSD link, whose controller takes and gives 16-bit linear samples at 8 kHz, has them halved
 * and doubled here through a half-band filter of 47 taps (a Kaiser window, flat to 3.4 kHz, 50 dB down from 4.6 kHz),
 * in integers.
 */

#ifndef DOS64_DRIVERS_AUDIO_BTAUDIO_HFPRATE_H
#define DOS64_DRIVERS_AUDIO_BTAUDIO_HFPRATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define HFPRATE_TAPS 47

    /** One direction's filter memory: the last samples at the higher rate. */
    typedef struct
    {
        int32_t history[HFPRATE_TAPS];
        bool    odd;  ///< Halving: a sample of the higher rate is waiting for its pair.
    } hfp_rate;

    /** Starts a filter, its memory silent. */
    void hfp_rate_init(hfp_rate *rate);

    /** Halves @p frames frames of the kernel's 16-bit stereo at 16 kHz, their mean, into 8 kHz mono; returns the
     * samples written, half the frames (one more or less when an odd count leaves a sample waiting). */
    size_t hfp_rate_down(hfp_rate *rate, const int16_t *pcm, size_t frames, int16_t *out);

    /** Doubles @p count samples of 8 kHz mono into 2 * @p count samples at 16 kHz. */
    size_t hfp_rate_up(hfp_rate *rate, const int16_t *in, size_t count, int16_t *out);

#define HFPRATE_WINDOW 128  ///< Samples of each byte's pairing compared before choosing one.

    /**
     * The microphone's bytes of a CVSD link made samples: 16-bit little-endian, though a controller may start them
     * on the odd byte of its SCO packets (the CSR8510 does). The bytes are one stream across packets, and the samples
     * start on the byte, even or odd, whose pairing gives the smoother signal.
     */
    typedef struct
    {
        uint64_t at;           ///< Bytes taken.
        uint8_t  last;         ///< The byte before the next.
        uint8_t  phase;        ///< The byte of each pair its samples start on: 0, even, or 1, odd.
        int16_t  previous[2];  ///< The last pair of each phase.
        uint32_t rough[2];     ///< Each phase's sum of differences between its pairs, in this window.
        unsigned counted;      ///< Pairs of phase 1 in this window.
    } hfp_voice_in;

    /** Starts the microphone's stream, on the packets' even bytes. */
    void hfp_voice_in_init(hfp_voice_in *in);

    /** Takes @p length bytes of a SCO packet into at most @p length / 2 + 1 samples in @p out; returns how many. */
    size_t hfp_voice_in_take(hfp_voice_in *in, const uint8_t *data, size_t length, int16_t *out);

#ifdef __cplusplus
}
#endif

#endif