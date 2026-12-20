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
 * @file keyevents.h
 * @brief The queue of key events a program takes in key event mode (D252).
 *
 * Each press and release of a key is an event, with whether it repeats a key that is held, the shift state after it,
 * the key word the layout gave for it and the time. A key that gives more than one key word, as a dead key followed by
 * a letter it does not combine with, gives the others as events without a key. Nothing here touches hardware, so it
 * is unit tested on the host.
 */

#ifndef DOS64_KERNEL_KEYEVENTS_H
#define DOS64_KERNEL_KEYEVENTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <dos64/syscalls.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define KEYEVENTS_SIZE 256  ///< Events the queue holds; a full queue drops the new ones.

    typedef struct
    {
        dos64_key_event events[KEYEVENTS_SIZE];
        uint32_t        head, tail;
        uint8_t         down[32];  ///< A bit for each key that is held, to tell repeats.
        uint32_t        dropped;   ///< Events lost to a full queue.
    } keyevents;

    /** Empties the queue and forgets which keys are held. */
    void keyevents_reset(keyevents *q);

    /**
     * Queues a key's press or release with the @p count key words it gave, the first with the key and the others as
     * events of their own. @p shifts is the state after the key, in DOS64_KEY_* bits.
     */
    void keyevents_key(keyevents *q, uint8_t key, bool released, uint32_t shifts, uint64_t time, const uint16_t *words,
                       size_t count);

    /** Takes up to @p count events, the oldest first; returns how many. */
    size_t keyevents_read(keyevents *q, dos64_key_event *events, size_t count);

    /** Whether an event waits. */
    bool keyevents_waiting(const keyevents *q);

#ifdef __cplusplus
}
#endif

#endif