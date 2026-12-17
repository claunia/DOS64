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
 * @file timer.h
 * @brief The system timer: a 1 kHz tick.
 *
 * The tick comes from the local APIC timer, calibrated against the HPET or the PIT, or from the PIT on machines
 * without an APIC. DOS programs see the same time as the traditional 18.2 Hz tick count.
 */

#ifndef DOS64_KERNEL_DEV_TIMER_H
#define DOS64_KERNEL_DEV_TIMER_H

#include <stdbool.h>
#include <stdint.h>

#define TIMER_HZ 1000

/** Starts the periodic tick. Interrupts must be enabled afterwards for it to run. */
void timer_init(void);

/** Milliseconds since timer_init(). */
uint64_t timer_ticks(void);

/** Microseconds since timer_init(): the milliseconds of timer_ticks(), and the HPET's microseconds within the tick. */
uint64_t timer_microseconds(void);

/** The traditional DOS tick count, about 18.2 per second, since timer_init(). */
uint64_t timer_dos_ticks(void);

/** Called on every tick, in the timer interrupt, with interrupts disabled. Keep it short; defer real work. */
typedef void (*timer_callback)(uint64_t ticks);

/** Adds a function to call on every tick. Returns false when all slots are taken. */
bool timer_on_tick(timer_callback callback);

/** Waits at least @p milliseconds, running deferred work and halting between ticks. Interrupts must be enabled. */
void timer_sleep(uint64_t milliseconds);

#endif  // DOS64_KERNEL_DEV_TIMER_H