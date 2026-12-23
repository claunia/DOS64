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
 * @file msbc.h
 * @brief mSBC for BTAUDIO.SYS's Hands-Free Profile: the speaker's frames made and the microphone's decoded (D384).
 *
 * Written from the Hands-Free Profile 1.8's appendix A (mSBC, its frame and the H2 synchronisation header of
 * transparent SCO data) and A2DP 1.3.2's appendix B (SBC's decoding: bit allocation, reconstruction, figure 12.3's
 * synthesis filter). mSBC is SBC at 16 kHz, mono, 15 blocks of 8 subbands, loudness, bitpool 26: frames of 57 bytes,
 * each 120 samples (7.5 ms), sent in packets of 60 bytes, a 2-byte H2 header with a sequence number of 0 to 3 before
 * the frame and a byte of padding after it. The encoder is sbc.c's; the decoder is this file's, in integers as drivers
 * have no floating point, and conceals lost or damaged frames by repeating the last good one, fading.
 */

#ifndef DOS64_DRIVERS_AUDIO_BTAUDIO_MSBC_H
#define DOS64_DRIVERS_AUDIO_BTAUDIO_MSBC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "sbc.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define MSBC_PACKET   60  ///< An H2 header, a frame and a byte of padding: what each transparent SCO packet carries.
#define MSBC_H2_FIRST 0x01
#define MSBC_RATE     16000

    /** The encoder of the speaker's side: sbc.c's in mSBC's settings, and the next H2 sequence number. */
    typedef struct
    {
        sbc_encoder sbc;
        uint8_t     sequence;
    } msbc_encoder;

    /** The decoder of the microphone's side: the synthesis filter's memory, the bytes of a frame not yet whole, the
     * last frame decoded for concealment, and counts of what came. */
    typedef struct
    {
        int64_t  v[160];                ///< Figure 12.3's V, the last ten blocks' matrixed samples, in Q12.
        uint8_t  pending[MSBC_PACKET];  ///< A header and frame being gathered from the SCO data.
        size_t   length;                ///< Bytes in pending.
        int16_t  last[MSBC_SAMPLES];    ///< The last frame decoded, repeated when one is lost.
        unsigned lost;                  ///< Frames concealed in a row.
        int      expected;              ///< The sequence number the next frame should have, -1 before the first.
        uint32_t frames;                ///< Frames decoded well.
        uint32_t concealed;             ///< Frames concealed: missing, damaged or failing their CRC.
        uint32_t crc_errors;            ///< Frames whose CRC was wrong.
    } msbc_decoder;

    /** The second byte of the H2 header of sequence number @p sequence (0 to 3): 08h, 38h, C8h or F8h. */
    uint8_t msbc_h2(unsigned sequence);

    /** The sequence number an H2 header's second byte carries, or -1 if it is none of the four. */
    int msbc_h2_sequence(uint8_t second);

    /** Starts an encoder, the first packet's sequence number 0. */
    void msbc_encoder_init(msbc_encoder *encoder);

    /** Encodes MSBC_SAMPLES frames of the kernel's 16-bit stereo, coding their mean, into a packet of MSBC_PACKET
     * bytes: H2 header, frame, padding. */
    void msbc_encode(msbc_encoder *encoder, const int16_t *pcm, uint8_t packet[MSBC_PACKET]);

    /** Starts a decoder, its filter silent. */
    void msbc_decoder_init(msbc_decoder *decoder);

    /** Decodes one frame of MSBC_FRAME_LENGTH bytes into MSBC_SAMPLES samples. False, with nothing written, when it
     * is not an mSBC frame or its CRC is wrong; the caller conceals it then. */
    bool msbc_decode_frame(msbc_decoder *decoder, const uint8_t *frame, int16_t *out);

    /** Conceals a lost frame into MSBC_SAMPLES samples: the last good frame again, at half the level of the one
     * before it, silence from the fourth lost in a row. */
    void msbc_conceal(msbc_decoder *decoder, int16_t *out);

    /**
     * Takes the bytes of transparent SCO packets as they came, however the controller cut them, finds the H2 headers
     * and decodes each frame, concealing those whose CRC fails and those a jump in the sequence numbers says were
     * lost (up to three). Writes the samples to @p out, at most @p max of them (frames beyond are dropped), and
     * returns how many, a multiple of MSBC_SAMPLES.
     */
    size_t msbc_receive(msbc_decoder *decoder, const uint8_t *data, size_t length, int16_t *out, size_t max);

#ifdef __cplusplus
}
#endif

#endif