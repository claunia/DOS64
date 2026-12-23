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
 * @file sbc.h
 * @brief The SBC encoder of BTAUDIO.SYS: the kernel's 16-bit PCM into A2DP's mandatory codec (D358, D372).
 *
 * Written from the Advanced Audio Distribution Profile's specification (A2DP 1.3.2), appendix B, "Technical
 * Specification of SBC": 4 or 8 subbands, 4, 8, 12 or 16 blocks, mono, dual channel, stereo and joint stereo, loudness
 * and SNR allocation, bitpools from 2 to 250. The analysis filter's prototype coefficients and the loudness offsets are
 * the specification's tables. Everything is in integers, as drivers have no floating point: samples go through the
 * filter in Q12, coefficients in Q31 and the matrix in Q28, with 64-bit sums.
 *
 * It also makes the frames of mSBC, the Hands-Free Profile's wide band speech codec (HFP 1.8, appendix A): SBC at
 * 16 kHz, mono, 15 blocks, 8 subbands, loudness and bitpool 26, under a syncword of its own and two reserved bytes in
 * place of the header's settings (D384).
 */

#ifndef DOS64_DRIVERS_AUDIO_BTAUDIO_SBC_H
#define DOS64_DRIVERS_AUDIO_BTAUDIO_SBC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SBC_SYNCWORD  0x9C
#define MSBC_SYNCWORD 0xAD  ///< mSBC's syncword (HFP 1.8, A.1).

/// The sampling frequencies, as the frame header numbers them (table 12.16).
#define SBC_FREQ_16000 0
#define SBC_FREQ_32000 1
#define SBC_FREQ_44100 2
#define SBC_FREQ_48000 3

/// The channel modes (table 12.18).
#define SBC_MODE_MONO         0
#define SBC_MODE_DUAL_CHANNEL 1
#define SBC_MODE_STEREO       2
#define SBC_MODE_JOINT_STEREO 3

/// The bit allocation methods (table 12.19).
#define SBC_ALLOCATION_LOUDNESS 0
#define SBC_ALLOCATION_SNR      1

#define SBC_BITPOOL_MIN   2
#define SBC_BITPOOL_MAX   250
#define SBC_SUBBANDS_MAX  8
#define SBC_BLOCKS_MAX    16
#define SBC_FRAME_MAX     524  ///< The longest frame: 8 subbands, 16 blocks, dual channel at bitpool 128.
#define SBC_FRAME_SAMPLES 128  ///< The most samples a channel a frame codes: 16 blocks of 8 subbands.

/// mSBC's fixed settings: 15 blocks of 8 subbands, 120 samples at 16 kHz, in frames of 57 bytes.
#define MSBC_BLOCKS       15
#define MSBC_BITPOOL      26
#define MSBC_FRAME_LENGTH 57
#define MSBC_SAMPLES      120

    /** How a stream is coded: what every frame's header says. */
    typedef struct
    {
        uint8_t frequency;   ///< SBC_FREQ_*.
        uint8_t blocks;      ///< 4, 8, 12 or 16.
        uint8_t mode;        ///< SBC_MODE_*.
        uint8_t allocation;  ///< SBC_ALLOCATION_*.
        uint8_t subbands;    ///< 4 or 8.
        uint8_t bitpool;     ///< 2 to 250, and at most 16 (one channel) or 32 (two) times the subbands.
        uint8_t msbc;        ///< Frames of mSBC: its syncword, reserved header and settings, which are then fixed.
    } sbc_config;

    /// The analysis and synthesis filters' prototype of 8 subbands, table 12.24, in Q31.
    extern const int32_t sbc_proto8[80];

    /** mSBC's settings: 16 kHz, 15 blocks, mono, loudness, 8 subbands, bitpool 26. */
    sbc_config sbc_msbc_config(void);

    /** An encoder: its configuration and each channel's last 80 samples, the analysis filter's memory. */
    typedef struct
    {
        sbc_config config;
        int32_t    x[2][80];
    } sbc_encoder;

    /** Whether a configuration is one the specification allows: SBC's, or exactly mSBC's when it says mSBC. */
    bool sbc_config_valid(const sbc_config *config);

    /** The sampling frequency in Hz of a frame header's number, 0 if it is none. */
    unsigned sbc_frequency_hz(unsigned frequency);

    /** The channels a mode codes: 1 or 2. */
    unsigned sbc_channels(const sbc_config *config);

    /** The bytes of each frame of a configuration (section 12.9), 0 if it is not valid. */
    size_t sbc_frame_length(const sbc_config *config);

    /** The samples a channel one frame codes: its blocks times its subbands. */
    unsigned sbc_frame_samples(const sbc_config *config);

    /** The bit rate in bits a second of a configuration (section 12.9). */
    unsigned sbc_bit_rate(const sbc_config *config);

    /** The CRC-8 of the bits of a frame the check covers (section 12.6.1.1): G(X) = X^8 + X^4 + X^3 + X^2 + 1, from
     * 0Fh, over @p bits bits of @p data, most significant first. */
    uint8_t sbc_crc8(const uint8_t *data, size_t bits);

    /** The bits each subband gets from the scale factors (section 12.6.3), the same in the encoder and the decoder. */
    void sbc_bit_allocation(const sbc_config *config, const uint8_t scale_factor[2][SBC_SUBBANDS_MAX],
                            uint8_t bits[2][SBC_SUBBANDS_MAX]);

    /** Starts an encoder, its filter's memory silent. False if the configuration is not valid. */
    bool sbc_encoder_init(sbc_encoder *encoder, const sbc_config *config);

    /** Changes the bitpool of a running encoder, as a source may without suspending the stream (A2DP, 4.3.2.6). */
    bool sbc_encoder_set_bitpool(sbc_encoder *encoder, uint8_t bitpool);

    /**
     * Encodes one frame: sbc_frame_samples() frames of the kernel's 16-bit stereo, left then right, which mono takes
     * the mean of and dual channel, stereo and joint stereo code as they are. Writes the frame to @p out and returns
     * its bytes, sbc_frame_length(), or 0 if @p size is too small.
     */
    size_t sbc_encode(sbc_encoder *encoder, const int16_t *pcm, uint8_t *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif