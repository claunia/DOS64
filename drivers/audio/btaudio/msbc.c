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
 * @file msbc.c
 * @brief mSBC for BTAUDIO.SYS's Hands-Free Profile: H2 headers, the encoder's packets and the decoder (D384).
 *
 * Written from HFP 1.8's appendix A and A2DP 1.3.2's appendix B. The decoder reads a frame's scale factors, checks
 * its CRC (over the two reserved bytes, as they are, and the scale factors), allocates the bits as sbc.c's encoder
 * did, reconstructs the subband samples in Q12 by 12.6.4's formula and runs figure 12.3's synthesis filter: the
 * samples matrixed into V (N[k][i] = cos((i + 0.5) * (k + 4) * pi / 8), in Q28), V's ten blocks windowed by the
 * prototype (sbc.c's table, times -8) and summed into each block's eight output samples, with 64-bit sums.
 */

#include "msbc.h"

/// Figure 12.3's matrix for 8 subbands, N[k][i] = cos((i + 0.5) * (k + 4) * pi / 8), in Q28, a row of 8 for each k.
static const int32_t matrix[16 * 8] = {
    189812531,  -189812531, -189812531, 189812531,  189812531,  -189812531, -189812531, 189812531,  149134749,
    -263277544, 52369160,   223195925,  -223195925, -52369160,  263277544,  -149134749, 102725802,  -248002024,
    248002024,  -102725802, -102725802, 248002024,  -248002024, 102725802,  52369160,   -149134749, 223195925,
    -263277544, 263277544,  -223195925, 149134749,  -52369160,  0,          0,          0,          0,
    0,          0,          0,          0,          -52369160,  149134749,  -223195925, 263277544,  -263277544,
    223195925,  -149134749, 52369160,   -102725802, 248002024,  -248002024, 102725802,  102725802,  -248002024,
    248002024,  -102725802, -149134749, 263277544,  -52369160,  -223195925, 223195925,  52369160,   -263277544,
    149134749,  -189812531, 189812531,  189812531,  -189812531, -189812531, 189812531,  189812531,  -189812531,
    -223195925, 52369160,   263277544,  149134749,  -149134749, -263277544, -52369160,  223195925,  -248002024,
    -102725802, 102725802,  248002024,  248002024,  102725802,  -102725802, -248002024, -263277544, -223195925,
    -149134749, -52369160,  52369160,   149134749,  223195925,  263277544,  -268435456, -268435456, -268435456,
    -268435456, -268435456, -268435456, -268435456, -268435456, -263277544, -223195925, -149134749, -52369160,
    52369160,   149134749,  223195925,  263277544,  -248002024, -102725802, 102725802,  248002024,  248002024,
    102725802,  -102725802, -248002024, -223195925, 52369160,   263277544,  149134749,  -149134749, -263277544,
    -52369160,  223195925,
};

#define SAMPLE_SHIFT 12  ///< The subband samples' and V's fraction bits.
#define H2_LENGTH    2

uint8_t msbc_h2(unsigned sequence)
{
    static const uint8_t second[4] = {0x08, 0x38, 0xC8, 0xF8};

    return second[sequence & 3];
}

int msbc_h2_sequence(uint8_t second)
{
    for(unsigned i = 0; i < 4; i++)
        if(msbc_h2(i) == second) return (int)i;

    return -1;
}

void msbc_encoder_init(msbc_encoder *encoder)
{
    sbc_config config = sbc_msbc_config();

    sbc_encoder_init(&encoder->sbc, &config);
    encoder->sequence = 0;
}

void msbc_encode(msbc_encoder *encoder, const int16_t *pcm, uint8_t packet[MSBC_PACKET])
{
    packet[0] = MSBC_H2_FIRST;
    packet[1] = msbc_h2(encoder->sequence);
    sbc_encode(&encoder->sbc, pcm, packet + H2_LENGTH, MSBC_FRAME_LENGTH);
    packet[MSBC_PACKET - 1] = 0;
    encoder->sequence       = (uint8_t)((encoder->sequence + 1) & 3);
}

void msbc_decoder_init(msbc_decoder *decoder)
{
    for(unsigned i = 0; i < 160; i++) decoder->v[i] = 0;

    for(unsigned i = 0; i < MSBC_SAMPLES; i++) decoder->last[i] = 0;

    decoder->length     = 0;
    decoder->lost       = 0;
    decoder->expected   = -1;
    decoder->frames     = 0;
    decoder->concealed  = 0;
    decoder->crc_errors = 0;
}

/** Reads @p count bits of a frame from bit @p *bit on, most significant first. */
static uint32_t get_bits(const uint8_t *frame, size_t *bit, unsigned count)
{
    uint32_t value = 0;

    while(count-- > 0)
    {
        value = value << 1 | (uint32_t)(frame[*bit / 8] >> (7 - *bit % 8) & 1);
        (*bit)++;
    }

    return value;
}

/** Figure 12.3 on one block: eight subband samples in Q12 into eight output samples. */
static void synthesise(msbc_decoder *decoder, const int32_t *s, int16_t *out)
{
    int64_t *v = decoder->v;

    for(unsigned i = 159; i >= 16; i--) v[i] = v[i - 16];

    for(unsigned k = 0; k < 16; k++)
    {
        int64_t sum = 0;

        for(unsigned i = 0; i < 8; i++) sum += (int64_t)matrix[k * 8 + i] * s[i];

        v[k] = sum >> 28;
    }

    // U takes V's blocks in pairs: the first 8 of every 32 and the last 8; W = U * D, D the prototype times -8.
    for(unsigned j = 0; j < 8; j++)
    {
        int64_t sum = 0;

        for(unsigned i = 0; i < 10; i++)
        {
            int64_t u = v[(i / 2) * 32 + (i & 1 ? 24 : 0) + j];

            sum += u * sbc_proto8[j + 8 * i];
        }

        // Q12 times Q31, times -8: back to whole samples, rounded.
        int64_t sample = -((sum + ((int64_t)1 << (31 - 3 + SAMPLE_SHIFT - 1))) >> (31 - 3 + SAMPLE_SHIFT));

        if(sample > 32767) sample = 32767;

        if(sample < -32768) sample = -32768;

        out[j] = (int16_t)sample;
    }
}

bool msbc_decode_frame(msbc_decoder *decoder, const uint8_t *frame, int16_t *out)
{
    if(frame[0] != MSBC_SYNCWORD || frame[1] != 0 || frame[2] != 0) return false;

    sbc_config config                            = sbc_msbc_config();
    uint8_t    scale_factor[2][SBC_SUBBANDS_MAX] = {{0}}, bits[2][SBC_SUBBANDS_MAX];
    size_t     bit                               = 32;

    for(unsigned sb = 0; sb < 8; sb++) scale_factor[0][sb] = (uint8_t)get_bits(frame, &bit, 4);

    uint8_t covered[6] = {frame[1], frame[2], frame[4], frame[5], frame[6], frame[7]};

    if(sbc_crc8(covered, 48) != frame[3])
    {
        decoder->crc_errors++;
        return false;
    }

    sbc_bit_allocation(&config, scale_factor, bits);

    int16_t samples[MSBC_SAMPLES];

    for(unsigned blk = 0; blk < MSBC_BLOCKS; blk++)
    {
        int32_t s[8];

        for(unsigned sb = 0; sb < 8; sb++)
        {
            unsigned count = bits[0][sb];

            if(count == 0)
            {
                s[sb] = 0;
                continue;
            }

            // 12.6.4: scale * ((2 * level + 1) / levels - 1), scale = 2^(scale factor + 1), in Q12.
            int64_t levels = ((int64_t)1 << count) - 1;
            int64_t level  = get_bits(frame, &bit, count);

            s[sb] = (int32_t)(((2 * level + 1 - levels) * ((int64_t)1 << (scale_factor[0][sb] + 1 + SAMPLE_SHIFT))) /
                              levels);
        }

        synthesise(decoder, s, samples + blk * 8);
    }

    for(unsigned i = 0; i < MSBC_SAMPLES; i++) out[i] = decoder->last[i] = samples[i];

    decoder->lost = 0;
    decoder->frames++;
    return true;
}

void msbc_conceal(msbc_decoder *decoder, int16_t *out)
{
    unsigned shift = decoder->lost + 1;

    for(unsigned i = 0; i < MSBC_SAMPLES; i++) out[i] = shift > 3 ? 0 : (int16_t)(decoder->last[i] >> shift);

    if(decoder->lost < 4) decoder->lost++;

    decoder->concealed++;
}

/** Whether the bytes gathered so far can still begin a header and a frame: 01h, one of H2's four, ADh, 00h, 00h. */
static bool plausible(const msbc_decoder *decoder)
{
    const uint8_t *p = decoder->pending;
    size_t         n = decoder->length;

    return (n < 1 || p[0] == MSBC_H2_FIRST) && (n < 2 || msbc_h2_sequence(p[1]) >= 0) &&
           (n < 3 || p[2] == MSBC_SYNCWORD) && (n < 4 || p[3] == 0) && (n < 5 || p[4] == 0);
}

size_t msbc_receive(msbc_decoder *decoder, const uint8_t *data, size_t length, int16_t *out, size_t max)
{
    size_t written = 0;

    for(size_t at = 0; at < length; at++)
    {
        decoder->pending[decoder->length++] = data[at];

        // Out of step: drop bytes from the front until what is left may begin a header.
        while(decoder->length > 0 && !plausible(decoder))
        {
            for(size_t i = 1; i < decoder->length; i++) decoder->pending[i - 1] = decoder->pending[i];

            decoder->length--;
        }

        if(decoder->length < H2_LENGTH + MSBC_FRAME_LENGTH) continue;

        int sequence = msbc_h2_sequence(decoder->pending[1]);

        // Frames a jump in the sequence numbers says went missing.
        if(decoder->expected >= 0)
            for(unsigned gap = (unsigned)(sequence - decoder->expected) & 3; gap > 0; gap--)
                if(written + MSBC_SAMPLES <= max)
                {
                    msbc_conceal(decoder, out + written);
                    written += MSBC_SAMPLES;
                }

        if(written + MSBC_SAMPLES <= max)
        {
            if(!msbc_decode_frame(decoder, decoder->pending + H2_LENGTH, out + written))
                msbc_conceal(decoder, out + written);

            written += MSBC_SAMPLES;
        }

        decoder->expected = (sequence + 1) & 3;
        decoder->length   = 0;
    }

    return written;
}