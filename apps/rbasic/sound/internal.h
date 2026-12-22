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
 * @file internal.h
 * @brief What the files of RBASIC's sound part share: the queue's operations.
 */

#ifndef RBASIC_SOUND_INTERNAL_H
#define RBASIC_SOUND_INTERNAL_H

#include "sound/sound.h"

/** The notes, pauses and SOUNDs waiting in the queue: PLAY(n). */
int      rbsnd_waiting(const rbsnd_state *s);
/** Puts a note's, a pause's or a SOUND's entries in the queue, waiting while it is full. */
void     rbsnd_queue_item(rbsnd_state *s, const rbsnd_entry *e, size_t n);
/** The end of PLAY or SOUND: in the foreground, waits until the last item put is the next to sound. */
void     rbsnd_finish(rbsnd_state *s, bool queued);
/** A duration in seconds as ticks of the music clock, as QBasic counts them. */
uint32_t rbsnd_seconds_ticks(double seconds);

#endif