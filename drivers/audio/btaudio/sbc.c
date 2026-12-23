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
 * @file sbc.c
 * @brief The SBC encoder of BTAUDIO.SYS (D358, D372).
 *
 * Written from A2DP 1.3.2's appendix B. The analysis filter is figure 12.5's: each block's new samples go into the
 * filter's memory, newest first, are windowed by the prototype (tables 12.23 and 12.24, here in Q31), summed in
 * 2 * subbands partial sums and matrixed into the subband samples. A subband's scale factor is the smallest whose
 * 2^(scale factor + 1) exceeds its largest sample (12.7.2); a subband of joint stereo is coded as the sum and
 * difference of its channels when their scale factors add up to less than the left and right ones' (12.7.3); the bits
 * are allocated as the decoder allocates them (12.6.3) and the samples quantised by 12.7.5's formula, in integers.
 */

#include "sbc.h"

/// Table 12.23, Proto_4_40, in Q31.
static const int32_t proto4[40] = {
    0,         1152230,   3203796,   5870595,   8240328,    8358117,    4006811,   -6571564,  23437125,  43891363,
    62010178,  69135936,  55569964,  13169340,  -61894188,  -166744266, 291184339, 418733200, 529648199, 605221457,
    632037363, 605221457, 529648199, 418733200, -291184339, -166744266, -61894188, 13169340,  55569964,  69135936,
    62010178,  43891363,  -23437125, -6571564,  4006811,    8358117,    8240328,   5870595,   3203796,   1152230,
};

/// Table 12.24, Proto_8_80, in Q31.
const int32_t sbc_proto8[80] = {
    0,         336243,     737138,    1191038,   1769354,   2447970,   3170548,   3830504,   4320362,    4517704,
    4283254,   3471542,    1937362,   -383982,   -3542770,  -7510125,  12153672,  17243030,  22459338,   27374475,
    31466061,  34154783,   34834004,  32896036,  27782384,  19021498,  6279423,   -10556558, -31440036,  -56070530,
    -83913220, -114218864, 146026618, 178208410, 209541558, 238793071, 264708601, 286183152, 302265850,  312222319,
    315583606, 312222319,  302265850, 286183152, 264708601, 238793071, 209541558, 178208410, -146026618, -114218864,
    -83913220, -56070530,  -31440036, -10556558, 6279423,   19021498,  27782384,  32896036,  34834004,   34154783,
    31466061,  27374475,   22459338,  17243030,  -12153672, -7510125,  -3542770,  -383982,   1937362,    3471542,
    4283254,   4517704,    4320362,   3830504,   3170548,   2447970,   1769354,   1191038,   737138,     336243,
};

/// The matrix of four subbands, M[i][k] = cos((i + 0.5) * (k - 2) * pi / 4), in Q28, a row of 8 for each i.
static const int32_t matrix4[4 * 8] = {
    189812531,  248002024,  268435456, 248002024,  189812531,  102725802,  0, -102725802,
    -189812531, 102725802,  268435456, 102725802,  -189812531, -248002024, 0, 248002024,
    -189812531, -102725802, 268435456, -102725802, -189812531, 248002024,  0, -248002024,
    189812531,  -248002024, 268435456, -248002024, 189812531,  -102725802, 0, 102725802,
};

/// The matrix of eight subbands, M[i][k] = cos((i + 0.5) * (k - 4) * pi / 8), in Q28, a row of 16 for each i.
static const int32_t matrix8[8 * 16] = {
    189812531,  223195925,  248002024,  263277544,  268435456,  263277544,  248002024,  223195925,  189812531,
    149134749,  102725802,  52369160,   0,          -52369160,  -102725802, -149134749, -189812531, -52369160,
    102725802,  223195925,  268435456,  223195925,  102725802,  -52369160,  -189812531, -263277544, -248002024,
    -149134749, 0,          149134749,  248002024,  263277544,  -189812531, -263277544, -102725802, 149134749,
    268435456,  149134749,  -102725802, -263277544, -189812531, 52369160,   248002024,  223195925,  0,
    -223195925, -248002024, -52369160,  189812531,  -149134749, -248002024, 52369160,   268435456,  52369160,
    -248002024, -149134749, 189812531,  223195925,  -102725802, -263277544, 0,          263277544,  102725802,
    -223195925, 189812531,  149134749,  -248002024, -52369160,  268435456,  -52369160,  -248002024, 149134749,
    189812531,  -223195925, -102725802, 263277544,  0,          -263277544, 102725802,  223195925,  -189812531,
    263277544,  -102725802, -149134749, 268435456,  -149134749, -102725802, 263277544,  -189812531, -52369160,
    248002024,  -223195925, 0,          223195925,  -248002024, 52369160,   -189812531, 52369160,   102725802,
    -223195925, 268435456,  -223195925, 102725802,  52369160,   -189812531, 263277544,  -248002024, 149134749,
    0,          -149134749, 248002024,  -263277544, 189812531,  -223195925, 248002024,  -263277544, 268435456,
    -263277544, 248002024,  -223195925, 189812531,  -149134749, 102725802,  -52369160,  0,          52369160,
    -102725802, 149134749,
};

/// Tables 12.21 and 12.22: the loudness offsets of each subband, by sampling frequency.
static const int8_t offset4[4][4] = {
    {-1, 0, 0, 0},
    {-2, 0, 0, 1},
    {-2, 0, 0, 1},
    {-2, 0, 0, 1},
};

static const int8_t offset8[4][8] = {
    {-2, 0, 0, 0, 0, 0, 0, 1},
    {-3, 0, 0, 0, 0, 0, 1, 2},
    {-4, 0, 0, 0, 0, 0, 1, 2},
    {-4, 0, 0, 0, 0, 0, 1, 2},
};

#define SAMPLE_SHIFT 12  ///< The subband samples' fraction bits.

unsigned sbc_frequency_hz(unsigned frequency)
{
    static const unsigned hz[4] = {16000, 32000, 44100, 48000};

    return frequency < 4 ? hz[frequency] : 0;
}

unsigned sbc_channels(const sbc_config *config) { return config->mode == SBC_MODE_MONO ? 1 : 2; }

sbc_config sbc_msbc_config(void)
{
    sbc_config config = {
        SBC_FREQ_16000, MSBC_BLOCKS, SBC_MODE_MONO, SBC_ALLOCATION_LOUDNESS, SBC_SUBBANDS_MAX, MSBC_BITPOOL, 1};

    return config;
}

bool sbc_config_valid(const sbc_config *config)
{
    if(config->msbc)
        return config->frequency == SBC_FREQ_16000 && config->blocks == MSBC_BLOCKS && config->mode == SBC_MODE_MONO &&
               config->allocation == SBC_ALLOCATION_LOUDNESS && config->subbands == 8 &&
               config->bitpool == MSBC_BITPOOL;

    if(config->frequency > SBC_FREQ_48000 || config->mode > SBC_MODE_JOINT_STEREO ||
       config->allocation > SBC_ALLOCATION_SNR)
        return false;

    if(config->blocks != 4 && config->blocks != 8 && config->blocks != 12 && config->blocks != 16) return false;

    if(config->subbands != 4 && config->subbands != 8) return false;

    bool one = config->mode == SBC_MODE_MONO || config->mode == SBC_MODE_DUAL_CHANNEL;

    return config->bitpool >= SBC_BITPOOL_MIN && config->bitpool <= SBC_BITPOOL_MAX &&
           config->bitpool <= (one ? 16u : 32u) * config->subbands;
}

size_t sbc_frame_length(const sbc_config *config)
{
    if(!sbc_config_valid(config)) return 0;

    unsigned channels = sbc_channels(config), samples;

    if(config->mode == SBC_MODE_MONO || config->mode == SBC_MODE_DUAL_CHANNEL)
        samples = config->blocks * channels * config->bitpool;
    else
        samples = (config->mode == SBC_MODE_JOINT_STEREO ? config->subbands : 0) + config->blocks * config->bitpool;

    return 4 + 4 * config->subbands * channels / 8 + (samples + 7) / 8;
}

unsigned sbc_frame_samples(const sbc_config *config) { return (unsigned)config->blocks * config->subbands; }

unsigned sbc_bit_rate(const sbc_config *config)
{
    size_t length = sbc_frame_length(config);

    if(length == 0) return 0;

    return (unsigned)(8 * length * sbc_frequency_hz(config->frequency) / sbc_frame_samples(config));
}

uint8_t sbc_crc8(const uint8_t *data, size_t bits)
{
    uint8_t crc = 0x0F;

    for(size_t i = 0; i < bits; i++)
    {
        unsigned bit = data[i / 8] >> (7 - i % 8) & 1;
        unsigned top = (crc >> 7) ^ bit;

        crc = (uint8_t)(crc << 1);

        if(top) crc ^= 0x1D;
    }

    return crc;
}

/** Section 12.6.3 for @p count channels from @p first together: one for mono and dual channel, each channel alone;
 * two for stereo and joint stereo, whose remaining bits go to each subband's channels in turn. */
static void allocate(const sbc_config *config, const uint8_t scale_factor[2][SBC_SUBBANDS_MAX],
                     uint8_t bits[2][SBC_SUBBANDS_MAX], unsigned first, unsigned count)
{
    unsigned subbands = config->subbands, total = subbands * count;
    int      bitneed[2 * SBC_SUBBANDS_MAX], allocated[2 * SBC_SUBBANDS_MAX];
    int      bitpool = config->bitpool, max_bitneed = 0;

    // Entries go subband by subband, each subband's channels in turn, as the remaining bits are given out.
    for(unsigned n = 0; n < total; n++)
    {
        unsigned sb = n / count, ch = first + n % count;
        int      sf = scale_factor[ch][sb], need;

        if(config->allocation == SBC_ALLOCATION_SNR)
            need = sf;
        else if(sf == 0)
            need = -5;
        else
        {
            int loudness = sf - (subbands == 4 ? offset4[config->frequency][sb] : offset8[config->frequency][sb]);

            need = loudness > 0 ? loudness / 2 : loudness;
        }

        bitneed[n] = need;

        if(need > max_bitneed) max_bitneed = need;
    }

    int bitcount = 0, slicecount = 0, bitslice = max_bitneed + 1;

    do
    {
        bitslice--;
        bitcount += slicecount;
        slicecount = 0;

        for(unsigned n = 0; n < total; n++)
            if(bitneed[n] > bitslice + 1 && bitneed[n] < bitslice + 16)
                slicecount++;
            else if(bitneed[n] == bitslice + 1)
                slicecount += 2;
    } while(bitcount + slicecount < bitpool);

    if(bitcount + slicecount == bitpool)
    {
        bitcount += slicecount;
        bitslice--;
    }

    for(unsigned n = 0; n < total; n++)
        if(bitneed[n] < bitslice + 2)
            allocated[n] = 0;
        else
            allocated[n] = bitneed[n] - bitslice < 16 ? bitneed[n] - bitslice : 16;

    for(unsigned n = 0; bitcount < bitpool && n < total; n++)
        if(allocated[n] >= 2 && allocated[n] < 16)
        {
            allocated[n]++;
            bitcount++;
        }
        else if(bitneed[n] == bitslice + 1 && bitpool > bitcount + 1)
        {
            allocated[n] = 2;
            bitcount += 2;
        }

    for(unsigned n = 0; bitcount < bitpool && n < total; n++)
        if(allocated[n] < 16)
        {
            allocated[n]++;
            bitcount++;
        }

    for(unsigned n = 0; n < total; n++) bits[first + n % count][n / count] = (uint8_t)allocated[n];
}

void sbc_bit_allocation(const sbc_config *config, const uint8_t scale_factor[2][SBC_SUBBANDS_MAX],
                        uint8_t bits[2][SBC_SUBBANDS_MAX])
{
    switch(config->mode)
    {
        case SBC_MODE_MONO:
            allocate(config, scale_factor, bits, 0, 1);
            break;
        case SBC_MODE_DUAL_CHANNEL:
            allocate(config, scale_factor, bits, 0, 1);
            allocate(config, scale_factor, bits, 1, 1);
            break;
        default:
            allocate(config, scale_factor, bits, 0, 2);
            break;
    }
}

bool sbc_encoder_init(sbc_encoder *encoder, const sbc_config *config)
{
    if(!sbc_config_valid(config)) return false;

    encoder->config = *config;

    for(unsigned ch = 0; ch < 2; ch++)
        for(unsigned i = 0; i < 80; i++) encoder->x[ch][i] = 0;

    return true;
}

bool sbc_encoder_set_bitpool(sbc_encoder *encoder, uint8_t bitpool)
{
    sbc_config config = encoder->config;

    config.bitpool = bitpool;

    if(!sbc_config_valid(&config)) return false;

    encoder->config.bitpool = bitpool;
    return true;
}

/** Figure 12.5 on a block: @p x holds the filter's 10 * subbands samples, newest first; the subband samples are
 * returned in Q12. */
static void analyse4(const int32_t *x, int32_t *out)
{
    int64_t y[8];

    for(unsigned i = 0; i < 8; i++)
    {
        int64_t sum = 0;

        for(unsigned k = 0; k < 5; k++) sum += (int64_t)proto4[i + k * 8] * x[i + k * 8];

        y[i] = sum >> (31 - SAMPLE_SHIFT);
    }

    for(unsigned i = 0; i < 4; i++)
    {
        int64_t sum = 0;

        for(unsigned k = 0; k < 8; k++) sum += matrix4[i * 8 + k] * y[k];

        out[i] = (int32_t)(sum >> 28);
    }
}

static void analyse8(const int32_t *x, int32_t *out)
{
    int64_t y[16];

    for(unsigned i = 0; i < 16; i++)
    {
        int64_t sum = 0;

        for(unsigned k = 0; k < 5; k++) sum += (int64_t)sbc_proto8[i + k * 16] * x[i + k * 16];

        y[i] = sum >> (31 - SAMPLE_SHIFT);
    }

    for(unsigned i = 0; i < 8; i++)
    {
        int64_t sum = 0;

        for(unsigned k = 0; k < 16; k++) sum += matrix8[i * 16 + k] * y[k];

        out[i] = (int32_t)(sum >> 28);
    }
}

/** The scale factor of a subband whose largest sample, in Q12, is @p peak: the smallest of 0 to 15 for which
 * 2^(scale factor + 1) exceeds it, 15 if none does. */
static uint8_t scale_factor_of(int32_t peak)
{
    uint8_t sf = 0;

    while(sf < 15 && peak >= (int32_t)1 << (sf + 1 + SAMPLE_SHIFT)) sf++;

    return sf;
}

static int32_t magnitude(int32_t value) { return value < 0 ? -value : value; }

/** Writes bits into a frame zeroed beforehand, most significant first. */
typedef struct
{
    uint8_t *data;
    size_t   bit;
} bit_writer;

static void put_bits(bit_writer *writer, uint32_t value, unsigned count)
{
    while(count-- > 0)
    {
        if(value >> count & 1) writer->data[writer->bit / 8] |= (uint8_t)(0x80 >> writer->bit % 8);

        writer->bit++;
    }
}

size_t sbc_encode(sbc_encoder *encoder, const int16_t *pcm, uint8_t *out, size_t size)
{
    const sbc_config *config   = &encoder->config;
    unsigned          subbands = config->subbands, blocks = config->blocks, channels = sbc_channels(config);
    unsigned          window = 10 * subbands;
    size_t            length = sbc_frame_length(config);

    if(length == 0 || size < length) return 0;

    int32_t samples[SBC_BLOCKS_MAX][2][SBC_SUBBANDS_MAX];

    for(unsigned blk = 0; blk < blocks; blk++)
    {
        const int16_t *block = pcm + 2 * blk * subbands;

        for(unsigned ch = 0; ch < channels; ch++)
        {
            int32_t *x = encoder->x[ch];

            for(unsigned i = window - 1; i >= subbands; i--) x[i] = x[i - subbands];

            // The block's first sample goes deepest: the newest is x[0].
            for(unsigned i = 0; i < subbands; i++)
            {
                const int16_t *frame = block + 2 * i;

                x[subbands - 1 - i] = channels == 1 ? (frame[0] + frame[1]) >> 1 : frame[ch];
            }

            if(subbands == 4)
                analyse4(x, samples[blk][ch]);
            else
                analyse8(x, samples[blk][ch]);
        }
    }

    uint8_t scale_factor[2][SBC_SUBBANDS_MAX] = {{0}}, bits[2][SBC_SUBBANDS_MAX];
    uint8_t join[SBC_SUBBANDS_MAX]            = {0};

    for(unsigned ch = 0; ch < channels; ch++)
        for(unsigned sb = 0; sb < subbands; sb++)
        {
            int32_t peak = 0;

            for(unsigned blk = 0; blk < blocks; blk++)
                if(magnitude(samples[blk][ch][sb]) > peak) peak = magnitude(samples[blk][ch][sb]);

            scale_factor[ch][sb] = scale_factor_of(peak);
        }

    // Joint stereo: the sum and the difference where they need smaller scale factors; never the last subband.
    if(config->mode == SBC_MODE_JOINT_STEREO)
        for(unsigned sb = 0; sb + 1 < subbands; sb++)
        {
            int32_t peak_mid = 0, peak_side = 0;

            for(unsigned blk = 0; blk < blocks; blk++)
            {
                int32_t left = samples[blk][0][sb], right = samples[blk][1][sb];
                int32_t mid = (left >> 1) + (right >> 1), side = (left >> 1) - (right >> 1);

                if(magnitude(mid) > peak_mid) peak_mid = magnitude(mid);

                if(magnitude(side) > peak_side) peak_side = magnitude(side);
            }

            uint8_t sf_mid = scale_factor_of(peak_mid), sf_side = scale_factor_of(peak_side);

            if(sf_mid + sf_side >= scale_factor[0][sb] + scale_factor[1][sb]) continue;

            join[sb]            = 1;
            scale_factor[0][sb] = sf_mid;
            scale_factor[1][sb] = sf_side;

            for(unsigned blk = 0; blk < blocks; blk++)
            {
                int32_t left = samples[blk][0][sb], right = samples[blk][1][sb];

                samples[blk][0][sb] = (left >> 1) + (right >> 1);
                samples[blk][1][sb] = (left >> 1) - (right >> 1);
            }
        }

    sbc_bit_allocation(config, scale_factor, bits);

    for(size_t i = 0; i < length; i++) out[i] = 0;

    // mSBC's header has its own syncword and two reserved bytes of zero, which its CRC covers as they are (A.1).
    if(config->msbc)
        out[0] = MSBC_SYNCWORD;
    else
    {
        out[0] = SBC_SYNCWORD;
        out[1] = (uint8_t)(config->frequency << 6 | (blocks / 4 - 1) << 4 | config->mode << 2 |
                           config->allocation << 1 | (subbands == 8));
        out[2] = config->bitpool;
    }

    bit_writer writer = {out, 32};

    if(config->mode == SBC_MODE_JOINT_STEREO)
        for(unsigned sb = 0; sb < subbands; sb++) put_bits(&writer, join[sb], 1);

    for(unsigned ch = 0; ch < channels; ch++)
        for(unsigned sb = 0; sb < subbands; sb++) put_bits(&writer, scale_factor[ch][sb], 4);

    // The check covers the header after the syncword, but its own byte, then the joins and the scale factors.
    uint8_t covered[2 + (SBC_SUBBANDS_MAX + 4 * 2 * SBC_SUBBANDS_MAX + 7) / 8];
    size_t  after = writer.bit - 32;

    covered[0] = out[1];
    covered[1] = out[2];

    for(size_t i = 0; i < (after + 7) / 8; i++) covered[2 + i] = out[4 + i];

    out[3] = sbc_crc8(covered, 16 + after);

    for(unsigned blk = 0; blk < blocks; blk++)
        for(unsigned ch = 0; ch < channels; ch++)
            for(unsigned sb = 0; sb < subbands; sb++)
            {
                unsigned count = bits[ch][sb];

                if(count == 0) continue;

                // 12.7.5: (sample / scale + 1) * levels / 2, with scale = 2^(scale factor + 1), floored.
                unsigned shift  = scale_factor[ch][sb] + 1 + SAMPLE_SHIFT;
                int64_t  levels = ((int64_t)1 << count) - 1;
                int64_t  value  = ((int64_t)samples[blk][ch][sb] + ((int64_t)1 << shift)) * levels >> (shift + 1);

                if(value < 0) value = 0;

                if(value > levels - 1) value = levels - 1;

                put_bits(&writer, (uint32_t)value, count);
            }

    return length;
}