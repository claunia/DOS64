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
 * @file keyevents.c
 * @brief The queue of key events a program takes in key event mode (D252).
 */

#include <base/string.h>

#include "console/keyevents.h"

void keyevents_reset(keyevents *q) { base_memset(q, 0, sizeof(*q)); }

static void put(keyevents *q, const dos64_key_event *event)
{
    if(q->tail - q->head == KEYEVENTS_SIZE)
    {
        q->dropped++;
        return;
    }

    q->events[q->tail++ % KEYEVENTS_SIZE] = *event;
}

void keyevents_key(keyevents *q, uint8_t key, bool released, uint32_t shifts, uint64_t time, const uint16_t *words,
                   size_t count)
{
    uint8_t         bit   = (uint8_t)(1 << (key % 8));
    bool            held  = q->down[key / 8] & bit;
    dos64_key_event event = {.key = key, .shifts = shifts, .time = time, .word = count ? words[0] : 0};

    if(released)
    {
        event.flags = DOS64_KEY_EVENT_RELEASED;
        q->down[key / 8] &= (uint8_t)~bit;
    }
    else
    {
        // A press of a key that is already down is the keyboard repeating it.
        event.flags = held ? DOS64_KEY_EVENT_REPEAT : 0;
        q->down[key / 8] |= bit;
    }

    put(q, &event);

    for(size_t i = 1; i < count; i++)
    {
        dos64_key_event more = {.flags = DOS64_KEY_EVENT_CHARACTER, .shifts = shifts, .time = time, .word = words[i]};

        put(q, &more);
    }
}

size_t keyevents_read(keyevents *q, dos64_key_event *events, size_t count)
{
    size_t taken = 0;

    while(taken < count && q->head != q->tail) events[taken++] = q->events[q->head++ % KEYEVENTS_SIZE];

    return taken;
}

bool keyevents_waiting(const keyevents *q) { return q->head != q->tail; }