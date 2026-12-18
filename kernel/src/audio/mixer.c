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
 * @file mixer.c
 * @brief The audio mixer: rings, resampling, mixing and clipping.
 */

#include <base/string.h>

#include "audio/mixer.h"

#define ONE (1ull << 32)

bool audio_format_valid(const audio_format *f)
{
    return f->rate >= 4000 && f->rate <= 192000 && (f->channels == 1 || f->channels == 2) &&
           (f->bits == 8 || f->bits == 16);
}

uint32_t audio_ring_used(const audio_ring *ring) { return ring->head - ring->tail; }

uint32_t audio_ring_free(const audio_ring *ring) { return ring->size - audio_ring_used(ring); }

uint32_t audio_ring_write(audio_ring *ring, const void *data, uint32_t length)
{
    uint32_t free = audio_ring_free(ring), at = ring->head & (ring->size - 1);

    if(length > free) length = free;

    uint32_t first = ring->size - at < length ? ring->size - at : length;

    base_memcpy(ring->data + at, data, first);
    base_memcpy(ring->data, (const uint8_t *)data + first, length - first);

    // The bytes are there before the reader sees them.
    __asm__ volatile("" ::: "memory");
    ring->head += length;
    return length;
}

uint32_t audio_ring_read(audio_ring *ring, void *data, uint32_t length)
{
    uint32_t used = audio_ring_used(ring), at = ring->tail & (ring->size - 1);

    if(length > used) length = used;

    uint32_t first = ring->size - at < length ? ring->size - at : length;

    base_memcpy(data, ring->data + at, first);
    base_memcpy((uint8_t *)data + first, ring->data, length - first);
    __asm__ volatile("" ::: "memory");
    ring->tail += length;
    return length;
}

void audio_resampler_init(audio_resampler *r, const audio_format *from, uint32_t to_rate)
{
    base_memset(r, 0, sizeof(*r));
    r->format = *from;
    r->step   = ((uint64_t)from->rate << 32) / to_rate;
}

void audio_capture_init(audio_resampler *r, uint32_t from_rate, const audio_format *to)
{
    base_memset(r, 0, sizeof(*r));
    r->format = *to;
    r->step   = ((uint64_t)from_rate << 32) / to->rate;
}

/** Reads one of the stream's frames as two 16-bit samples: false when the ring has no whole frame. */
static bool read_frame(audio_resampler *r, audio_ring *ring, int32_t frame[2])
{
    uint8_t  bytes[4];
    uint32_t size = audio_frame_bytes(&r->format);

    if(audio_ring_used(ring) < size) return false;

    audio_ring_read(ring, bytes, size);

    for(int c = 0; c < r->format.channels; c++)
        frame[c] =
            r->format.bits == 8 ? ((int32_t)bytes[c] - 128) * 256 : (int16_t)(bytes[2 * c] | bytes[2 * c + 1] << 8);

    if(r->format.channels == 1) frame[1] = frame[0];

    return true;
}

/** The sample between a and b, at the phase's fraction. */
static int32_t between(int32_t a, int32_t b, uint64_t phase)
{ return a + (int32_t)(((int64_t)(b - a) * (int64_t)(phase & 0xFFFFFFFFu)) >> 32); }

uint32_t audio_mix(audio_resampler *r, audio_ring *ring, int32_t *sums, uint32_t frames, uint32_t left, uint32_t right)
{
    uint32_t made = 0;

    while(made < frames)
    {
        // Two frames to interpolate between.
        while(r->valid < 2)
        {
            if(!read_frame(r, ring, r->valid ? r->b : r->a))
            {
                if(r->playing) r->underruns++;

                r->playing = false;
                return made;
            }

            r->valid++;
        }

        if(r->phase >= ONE)
        {
            r->phase -= ONE;
            r->a[0]  = r->b[0];
            r->a[1]  = r->b[1];
            r->valid = 1;
            continue;
        }

        sums[2 * made] += (between(r->a[0], r->b[0], r->phase) * (int32_t)left) >> 8;
        sums[2 * made + 1] += (between(r->a[1], r->b[1], r->phase) * (int32_t)right) >> 8;
        r->phase += r->step;
        r->playing = true;
        made++;
    }

    return made;
}

void audio_clip(const int32_t *sums, int16_t *out, uint32_t frames)
{
    for(uint32_t i = 0; i < 2 * frames; i++)
        out[i] = (int16_t)(sums[i] > 32767 ? 32767 : sums[i] < -32768 ? -32768 : sums[i]);
}

uint32_t audio_capture(audio_resampler *r, const int16_t *in, uint32_t frames, audio_ring *ring)
{
    uint32_t taken = 0, written = 0, size = audio_frame_bytes(&r->format);

    for(;;)
    {
        while(r->valid < 2)
        {
            if(taken == frames) return written;

            int32_t *frame = r->valid ? r->b : r->a;

            frame[0] = in[2 * taken];
            frame[1] = in[2 * taken + 1];
            taken++;
            r->valid++;
        }

        if(r->phase >= ONE)
        {
            r->phase -= ONE;
            r->a[0]  = r->b[0];
            r->a[1]  = r->b[1];
            r->valid = 1;
            continue;
        }

        int32_t sample[2] = {between(r->a[0], r->b[0], r->phase), between(r->a[1], r->b[1], r->phase)};
        uint8_t bytes[4];

        r->phase += r->step;

        if(r->format.channels == 1) sample[0] = (sample[0] + sample[1]) / 2;

        for(int c = 0; c < r->format.channels; c++)
            if(r->format.bits == 8)
                bytes[c] = (uint8_t)((sample[c] >> 8) + 128);
            else
            {
                bytes[2 * c]     = (uint8_t)sample[c];
                bytes[2 * c + 1] = (uint8_t)(sample[c] >> 8);
            }

        // What does not fit is lost: the program reads too slowly.
        if(audio_ring_free(ring) < size)
            r->underruns++;
        else
        {
            audio_ring_write(ring, bytes, size);
            written++;
        }
    }
}