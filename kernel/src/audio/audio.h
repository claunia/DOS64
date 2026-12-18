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
 * @file audio.h
 * @brief Audio: the sound cards' devices, the programs' streams on them, and their system calls (D163).
 */

#ifndef DOS64_KERNEL_AUDIO_AUDIO_H
#define DOS64_KERNEL_AUDIO_AUDIO_H

#include <stdint.h>

/** Registers the audio system calls. */
void audio_syscalls_init(void);

/**
 * Plays a square wave of @p hz for @p milliseconds on the first device, replacing the one playing, and holds the device
 * playing until audio_beep_release(); 0 Hz plays nothing, but keeps holding it (D168). Not from interrupt handlers.
 */
void audio_beep(uint32_t hz, uint32_t milliseconds);

/** Lets the device the beep holds stop, when nothing else plays on it. */
void audio_beep_release(void);

/** Closes the streams of a process that ended. */
void audio_process_ended(uint64_t owner);

#endif  // DOS64_KERNEL_AUDIO_AUDIO_H