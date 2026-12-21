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

#include <stdbool.h>
#include <stdint.h>

#include "audio/mixer.h"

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

/**
 * Opens a stream of the kernel's own on the default device, which no process reaches or closes, its ring @p ring bytes;
 * with @p cd, a CD's audio, which the device's CD volume scales too (D267). Its number, or a negated DOS64_E_* code,
 * DOS64_E_NO_AUDIO without a sound card.
 */
int audio_kernel_open(const audio_format *format, uint32_t ring, bool cd);

/** The bytes a kernel stream takes now, and those written that have not played. */
uint32_t audio_kernel_room(int number);
uint32_t audio_kernel_queued(int number);

/** Writes to a kernel stream, without waiting: the bytes it took. */
uint32_t audio_kernel_write(int number, const void *data, uint32_t length);

/** A kernel stream's volume, each channel 0 to 255. */
void audio_kernel_volume(int number, uint8_t left, uint8_t right);

/** Closes a kernel stream, dropping what had not played. */
void audio_kernel_close(int number);

#endif  // DOS64_KERNEL_AUDIO_AUDIO_H