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
 * @file refresh.h
 * @brief The display's refresh rate, and its frames: what WAIT_RETRACE waits for and the screen is redrawn at.
 *
 * UEFI's GOP gives no rate and DOS64 has no display driver of its own, so the rate is the EDID's for the mode the
 * display shows, and 60 Hz without one. Where the VGA's status register shows the display's own retraces, at the rate
 * the EDID gives, the frames follow them.
 */

#ifndef DOS64_KERNEL_DEV_REFRESH_H
#define DOS64_KERNEL_DEV_REFRESH_H

#include <stdbool.h>
#include <stdint.h>

/** Works out the rate. Call once the timer ticks and interrupts are on. */
void refresh_init(void);

/** The display's refresh rate in millihertz. */
uint32_t refresh_millihertz(void);

/** How it is known: DOS64_REFRESH_ASSUMED, DOS64_REFRESH_DERIVED or DOS64_REFRESH_MEASURED. */
uint32_t refresh_source(void);

/** Whether a frame starts at the timer's tick @p ticks: the first tick at or after its start. */
bool refresh_frame_starts(uint64_t ticks);

/** Waits for the start of the display's next frame. */
void refresh_wait(void);

#endif  // DOS64_KERNEL_DEV_REFRESH_H