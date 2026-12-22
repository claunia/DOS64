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
 * @file rawkeys.h
 * @brief The queue of raw key events (D089), and the shift and lock state they leave.
 *
 * In raw mode a key's press or release is queued as its set 1 code, 0x80 added for E0 keys, with
 * DOS64_KEYBOARD_RELEASED for a release, while the shift and lock state still follows it. The queue also keeps the
 * state as it was before the oldest event still waiting, so that when raw mode ends the events nobody read can go
 * through the layout from the state they were typed in, and become key words for the next program (D363). Nothing
 * here touches hardware, so it is unit tested on the host.
 */

#ifndef DOS64_KERNEL_RAWKEYS_H
#define DOS64_KERNEL_RAWKEYS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define RAWKEYS_SIZE 128  ///< Events the queue holds; a full queue drops the new ones.

    typedef struct
    {
        uint16_t events[RAWKEYS_SIZE];  ///< Key | DOS64_KEYBOARD_RELEASED.
        uint32_t head, tail;
        uint32_t base;  ///< The shift and lock state before the oldest event waiting, in KBD_* bits.
    } rawkeys;

    /** The shift and lock bits (KBD_*) raw events change: the modifiers, the locks and whether lock keys are down. */
    uint32_t rawkeys_state_bits(void);

    /**
     * The shift and lock state @p state becomes with @p event: a modifier's bit follows its key, with the combined
     * Ctrl and Alt bits, and a lock key toggles its lock when pressed, but not when a held key repeats. Other bits are
     * kept.
     */
    uint32_t rawkeys_state(uint32_t state, uint16_t event);

    /** Empties the queue; @p state is the shift and lock state now. */
    void rawkeys_reset(rawkeys *q, uint32_t state);

    /** Queues an event; false when the queue is full and it is lost. */
    bool rawkeys_add(rawkeys *q, uint16_t event);

    /** Takes up to @p count events, the oldest first; returns how many. */
    size_t rawkeys_read(rawkeys *q, uint16_t *events, size_t count);

    /**
     * Takes every event waiting, up to @p count, and the shift and lock state before the first of them in @p state,
     * emptying the queue: what nobody read, for the layout when raw mode ends. Returns how many.
     */
    size_t rawkeys_take(rawkeys *q, uint16_t *events, size_t count, uint32_t *state);

#ifdef __cplusplus
}
#endif

#endif