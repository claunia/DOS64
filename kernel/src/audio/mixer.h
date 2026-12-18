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
 * @file mixer.h
 * @brief The audio mixer: programs' streams converted, resampled and mixed into a device's 16-bit stereo.
 *
 * A stream's samples wait in a ring, written by its program and read in the device's interrupt: one writer and one
 * reader, so the ring needs no lock, each side moving its own counter after the bytes it copied. A resampler reads the
 * stream's frames, 8-bit unsigned or 16-bit signed, mono or stereo, at any rate, and makes the device's, with linear
 * interpolation in 32.32 fixed point; mixing adds them, scaled by the stream's volume, into 32-bit sums, which are
 * clipped to 16 bits at the end. Capture goes the other way: the device's frames, resampled and converted to the
 * stream's format, into its ring. No floating point: the kernel does not touch the vector registers.
 */

#ifndef DOS64_KERNEL_AUDIO_MIXER_H
#define DOS64_KERNEL_AUDIO_MIXER_H

#include <stdbool.h>
#include <stdint.h>

/** A stream's or a device's format. */
typedef struct
{
    uint32_t rate;      ///< Frames a second.
    uint8_t  channels;  ///< 1 or 2.
    uint8_t  bits;      ///< 8 (unsigned) or 16 (signed, little-endian).
} audio_format;

/** Bytes of one frame of @p format. */
static inline uint32_t audio_frame_bytes(const audio_format *format) { return format->channels * format->bits / 8u; }

/** Whether @p format is one streams may have. */
bool audio_format_valid(const audio_format *format);

/** A ring of bytes for one writer and one reader; @c size is a power of two. */
typedef struct
{
    uint8_t          *data;
    uint32_t          size;
    volatile uint32_t head;  ///< Bytes written, counting on forever.
    volatile uint32_t tail;  ///< Bytes read.
} audio_ring;

uint32_t audio_ring_used(const audio_ring *ring);
uint32_t audio_ring_free(const audio_ring *ring);

/** Writes at most @p length bytes: how many fit. */
uint32_t audio_ring_write(audio_ring *ring, const void *data, uint32_t length);

/** Reads at most @p length bytes: how many there were. */
uint32_t audio_ring_read(audio_ring *ring, void *data, uint32_t length);

/** A stream's resampler between its format and the device's rate. */
typedef struct
{
    audio_format format;
    uint64_t     step;   ///< The input's frames for one output frame, in 32.32.
    uint64_t     phase;  ///< Where between frames a and b the next output frame is, in 32.32.
    int32_t      a[2], b[2];
    uint8_t      valid;    ///< Frames held: a, then b.
    bool         playing;  ///< It made frames: running dry now is an underrun.
    uint32_t     underruns;
} audio_resampler;

/** Starts a resampler from @p from's frames to @p to_rate. */
void audio_resampler_init(audio_resampler *r, const audio_format *from, uint32_t to_rate);

/**
 * Adds up to @p frames stereo frames of the stream's ring to @p sums (left and right in turn), scaled by @p left and
 * @p right (0 to 256 for full): the frames made before the ring ran dry, which counts an underrun.
 */
uint32_t audio_mix(audio_resampler *r, audio_ring *ring, int32_t *sums, uint32_t frames, uint32_t left, uint32_t right);

/** Clips @p frames stereo frames of sums to 16-bit samples. */
void audio_clip(const int32_t *sums, int16_t *out, uint32_t frames);

/**
 * Capture: converts @p frames 16-bit stereo frames at the resampler's input rate into the stream's format, written to
 * @p ring: the frames written; those that do not fit are lost. Here the resampler's format is the stream's, and its
 * step goes from the device's rate to the stream's.
 */
uint32_t audio_capture(audio_resampler *r, const int16_t *in, uint32_t frames, audio_ring *ring);

/** Starts a capture resampler: from the device's @p from_rate 16-bit stereo to the stream's @p to. */
void audio_capture_init(audio_resampler *r, uint32_t from_rate, const audio_format *to);

#endif  // DOS64_KERNEL_AUDIO_MIXER_H