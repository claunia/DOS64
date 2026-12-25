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
 * @file display_timing.h
 * @brief The display's refresh rate worked out from its timings: an EDID's for a resolution, or retraces seen.
 *
 * Kept apart from the hardware, so that the host's tests can give it timings and EDIDs.
 */

#ifndef DOS64_KERNEL_DEV_DISPLAY_TIMING_H
#define DOS64_KERNEL_DEV_DISPLAY_TIMING_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/** The lowest and highest refresh rates believed, in millihertz. */
#define DISPLAY_TIMING_LOWEST  23000
#define DISPLAY_TIMING_HIGHEST 250000

    /** The frames a second of a timing, in millihertz, rounded: @p pixel_clock / (@p htotal * @p vtotal). */
    uint32_t display_timing_millihertz(uint64_t pixel_clock, uint32_t htotal, uint32_t vtotal);

    /**
     * The refresh rate of the mode @p width by @p height in an EDID of @p size bytes, in millihertz: the first
     * detailed timing of that size, in the base block and then in the CEA-861 extensions, or else a standard timing
     * of it. 0 when the EDID is not valid or has no such timing.
     */
    uint32_t display_timing_from_edid(const uint8_t *edid, size_t size, uint32_t width, uint32_t height);

    /**
     * The rate of the vertical retraces seen at @p count times, in microseconds and in order, in millihertz; 0 when
     * there are fewer than three, or they are not evenly spaced, or their rate is not a display's.
     */
    uint32_t display_timing_from_retraces(const uint64_t *times, size_t count);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_KERNEL_DEV_DISPLAY_TIMING_H