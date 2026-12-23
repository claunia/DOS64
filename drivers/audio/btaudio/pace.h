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
 * @file pace.h
 * @brief BTAUDIO.SYS's pace: how many media packets are due, from the kernel's clock, so that the mixer is read at
 * its device's rate and nothing drifts (D378).
 *
 * A Bluetooth sink has no clock the source can see: DOS64 sends at the rate the stream was configured with, measured
 * against the kernel's milliseconds since the stream started, a little ahead to fill the sink's buffer at first. The
 * mixer is read for every packet due whether it can be sent or not, so programs' streams drain at their rate however
 * the radio goes; what falls too far behind (deferred work held up) is read and dropped rather than sent late.
 */

#ifndef DOS64_DRIVERS_AUDIO_BTAUDIO_PACE_H
#define DOS64_DRIVERS_AUDIO_BTAUDIO_PACE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct
    {
        uint32_t rate;     ///< Frames a second.
        uint32_t unit;     ///< Frames a packet.
        uint32_t lead;     ///< Frames kept ahead of the clock.
        uint32_t behind;   ///< Frames late past which packets are dropped instead of sent.
        uint64_t start;    ///< The clock's milliseconds when the stream started.
        uint64_t done;     ///< Frames read from the mixer since.
        uint64_t dropped;  ///< Frames of those dropped as late.
    } pace;

    /** Starts the pace at @p now: @p unit frames a packet at @p rate, @p lead_ms ahead, dropping past @p behind_ms. */
    void pace_start(pace *p, uint32_t rate, uint32_t unit, uint32_t lead_ms, uint32_t behind_ms, uint64_t now);

    /**
     * The packets due at @p now, at most @p max: those to send, as the return value, and in @p drop those so late
     * that they are to be read from the mixer and dropped first. Both count as done once returned.
     */
    unsigned pace_due(pace *p, uint64_t now, unsigned max, unsigned *drop);

    /** Milliseconds until the next packet is due, 0 when one is due already. */
    uint32_t pace_wait(const pace *p, uint64_t now);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_AUDIO_BTAUDIO_PACE_H