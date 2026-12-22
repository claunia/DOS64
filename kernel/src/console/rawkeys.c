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
 * @file rawkeys.c
 * @brief The queue of raw key events (D089), and the shift and lock state they leave (D363).
 */

#include <kbd/layout.h>
#include <kbd/scancode.h>

#include <dos64/syscalls.h>

#include "console/rawkeys.h"

#define MODIFIERS \
    (KBD_SHIFT | KBD_CTRL | KBD_ALT | KBD_LEFT_CTRL_DOWN | KBD_RIGHT_CTRL_DOWN | KBD_LEFT_ALT_DOWN | KBD_RIGHT_ALT_DOWN)
#define LOCKS \
    (KBD_SCROLL_LOCK | KBD_NUM_LOCK | KBD_CAPS_LOCK | KBD_SCROLL_LOCK_DOWN | KBD_NUM_LOCK_DOWN | KBD_CAPS_LOCK_DOWN)

uint32_t rawkeys_state_bits(void) { return MODIFIERS | LOCKS; }

uint32_t rawkeys_state(uint32_t state, uint16_t event)
{
    uint8_t  key      = (uint8_t)event;
    bool     released = event & DOS64_KEYBOARD_RELEASED;
    uint32_t bit = 0, lock_bit = 0, down_bit = 0;

    switch(key)
    {
        case KEY_LEFT_SHIFT:
            bit = KBD_LEFT_SHIFT;
            break;
        case KEY_RIGHT_SHIFT:
            bit = KBD_RIGHT_SHIFT;
            break;
        case KEY_LEFT_CTRL:
            bit = KBD_LEFT_CTRL_DOWN;
            break;
        case KEY_RIGHT_CTRL:
            bit = KBD_RIGHT_CTRL_DOWN;
            break;
        case KEY_LEFT_ALT:
            bit = KBD_LEFT_ALT_DOWN;
            break;
        case KEY_RIGHT_ALT:
            bit = KBD_RIGHT_ALT_DOWN;
            break;
        case KEY_CAPS_LOCK:
            lock_bit = KBD_CAPS_LOCK;
            down_bit = KBD_CAPS_LOCK_DOWN;
            break;
        case KEY_NUM_LOCK:
            lock_bit = KBD_NUM_LOCK;
            down_bit = KBD_NUM_LOCK_DOWN;
            break;
        case KEY_SCROLL_LOCK:
            lock_bit = KBD_SCROLL_LOCK;
            down_bit = KBD_SCROLL_LOCK_DOWN;
            break;
        default:
            return state;
    }

    if(bit)
    {
        state = released ? state & ~bit : state | bit;
        state &= ~(uint32_t)(KBD_CTRL | KBD_ALT);

        if(state & (KBD_LEFT_CTRL_DOWN | KBD_RIGHT_CTRL_DOWN)) state |= KBD_CTRL;
        if(state & (KBD_LEFT_ALT_DOWN | KBD_RIGHT_ALT_DOWN)) state |= KBD_ALT;

        return state;
    }

    if(released) return state & ~down_bit;

    // A held lock key repeats its press, which does not toggle the lock again.
    if(!(state & down_bit)) state = (state ^ lock_bit) | down_bit;

    return state;
}

void rawkeys_reset(rawkeys *q, uint32_t state)
{
    q->head = q->tail = 0;
    q->base           = state;
}

bool rawkeys_add(rawkeys *q, uint16_t event)
{
    if(q->tail - q->head >= RAWKEYS_SIZE) return false;

    q->events[q->tail++ % RAWKEYS_SIZE] = event;

    return true;
}

size_t rawkeys_read(rawkeys *q, uint16_t *events, size_t count)
{
    size_t taken = 0;

    while(taken < count && q->head != q->tail)
    {
        uint16_t event = q->events[q->head++ % RAWKEYS_SIZE];

        q->base         = rawkeys_state(q->base, event);
        events[taken++] = event;
    }

    return taken;
}

size_t rawkeys_take(rawkeys *q, uint16_t *events, size_t count, uint32_t *state)
{
    *state = q->base;

    size_t taken = 0;

    while(taken < count && q->head != q->tail) events[taken++] = q->events[q->head++ % RAWKEYS_SIZE];

    q->head = q->tail;

    return taken;
}