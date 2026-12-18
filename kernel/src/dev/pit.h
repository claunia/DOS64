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
 * @file pit.h
 * @brief 8254 programmable interval timer.
 */

#ifndef DOS64_KERNEL_DEV_PIT_H
#define DOS64_KERNEL_DEV_PIT_H

#include <stdint.h>

#define PIT_FREQUENCY 1193182

/** Busy-waits about 10 ms using channel 2, without interrupts. Used to calibrate when there is no HPET. */
void pit_wait_10ms(void);

/** Makes channel 0 interrupt @p hz times a second on IRQ 0. */
void pit_start_periodic(uint32_t hz);

/** Sounds the PC speaker: channel 2 makes a square wave of @p hz, which the speaker plays. */
void pit_speaker_on(uint32_t hz);

/** Silences the PC speaker. */
void pit_speaker_off(void);

#endif  // DOS64_KERNEL_DEV_PIT_H