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
 * @file beep.h
 * @brief Beeps through the PC speaker (D167).
 */

#ifndef DOS64_KERNEL_AUDIO_BEEP_H
#define DOS64_KERNEL_AUDIO_BEEP_H

#include <stdint.h>

/** The bell's tone, which the console sounds for BEL (07h). */
#define BEEP_BELL_HZ 896
#define BEEP_BELL_MS 120

/**
 * Sounds @p hz on the PC speaker for @p milliseconds (at most 10 s), replacing any beep that sounds, without waiting.
 * A frequency outside 20 to 20000 Hz, or no time, silences it.
 */
void beep(uint32_t hz, uint32_t milliseconds);

/** A note of a sequence: a tone, or with 0 Hz a silence, for a time. */
typedef struct
{
    uint16_t hz;
    uint16_t milliseconds;
} beep_note;

#define BEEP_NOTES_MAX 32  ///< The longest sequence; the notes after are left out.

/**
 * Sounds @p count notes one after the other, as beep() sounds one, replacing any beep or sequence that sounds and
 * without waiting; a beep() replaces the sequence in turn. Callable from interrupt handlers.
 */
void beep_notes(const beep_note *notes, unsigned count);

/** Registers DOS64_SYS_AUDIO_BEEP. */
void beep_syscalls_init(void);

#endif  // DOS64_KERNEL_AUDIO_BEEP_H