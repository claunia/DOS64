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
 * @file reorder.c
 * @brief The 802.11 layer's receive window of a Block Ack session (D309): the frames of an A-MPDU put back in the
 * order of their sequence numbers (IEEE 802.11-2020 10.25.6.6).
 *
 * An access point sends the frames of a session many at a time, and sends again, later, those the station did not
 * acknowledge: they come out of order. The window starts at the sequence number waited for. A frame that is the one
 * waited for is released at once, with those held that follow it; one further in the window is held, in the pool the
 * station's sessions share; one past the window moves the window, so that it is its last frame, and what leaves the
 * window is released in order, the frames missing given up. One before the window is a duplicate, and dropped.
 * Sequence numbers are 12 bits: one is ahead of another when it is less than 2048 past it.
 *
 * A frame missing is waited for a while, then given up (wifi_reorder_expire()), as the access point may never send
 * it again; its Block Ack Request, which tells so, moves the window too (wifi_reorder_move()). Nothing here touches
 * a device or the station: the host's unit tests drive it.
 */

#include <base/string.h>
#include <net/wifi.h>

#define MASK (WIFI_SEQUENCES - 1)

/** How far sequence number @p a is past @p b, modulo 4096. */
static unsigned ahead(uint16_t a, uint16_t b) { return (unsigned)(a - b) & MASK; }

/** A frame of the pool not in use, taken; -1 when all are. */
static int pool_take(wifi_reorder_pool *pool)
{
    for(int i = 0; i < WIFI_BA_WINDOW; i++)
        if(!(pool->used >> i & 1))
        {
            pool->used |= 1ull << i;
            return i;
        }

    return -1;
}

/** Releases the frame held for sequence number @p sequence, when there is one, and frees it. */
static void release_held(wifi_reorder *r, wifi_reorder_pool *pool, uint16_t sequence, wifi_reorder_release release,
                         void *context)
{
    int8_t *slot = &r->slot[sequence % WIFI_BA_WINDOW];

    if(*slot < 0) return;

    int at = *slot;

    // Freed first: the release may hand in frames itself.
    *slot = -1;
    r->held--;

    if(release) release(context, pool->data[at], pool->length[at]);

    pool->used &= ~(1ull << at);
}

/** Releases the frames held from the window's start on, while none is missing, moving the start past them. */
static void release_run(wifi_reorder *r, wifi_reorder_pool *pool, uint64_t now, wifi_reorder_release release,
                        void *context)
{
    while(r->held && r->slot[r->start % WIFI_BA_WINDOW] >= 0)
    {
        uint16_t sequence = r->start;

        r->start = (r->start + 1) & MASK;
        release_held(r, pool, sequence, release, context);
    }

    // What is still held waits for the frame now missing, from now.
    r->since = now;
}

/**
 * Moves the window's start to @p start, releasing the frames held before it in order: the sequence numbers given up,
 * those that had no frame.
 */
static unsigned advance(wifi_reorder *r, wifi_reorder_pool *pool, uint16_t start, wifi_reorder_release release,
                        void *context)
{
    unsigned given_up = 0;

    while(r->start != start)
    {
        // Nothing held: the rest of the way has no frame.
        if(!r->held)
        {
            given_up += ahead(start, r->start);
            r->start = start;
            break;
        }

        uint16_t sequence = r->start;

        r->start = (r->start + 1) & MASK;

        if(r->slot[sequence % WIFI_BA_WINDOW] >= 0)
            release_held(r, pool, sequence, release, context);
        else
            given_up++;
    }

    return given_up;
}

void wifi_reorder_start(wifi_reorder *reorder, uint16_t start, unsigned size)
{
    base_memset(reorder, 0, sizeof(*reorder));
    base_memset(reorder->slot, -1, sizeof(reorder->slot));
    reorder->start = start & MASK;
    reorder->size  = (uint16_t)(size < 1 ? 1 : size > WIFI_BA_WINDOW ? WIFI_BA_WINDOW : size);
}

unsigned wifi_reorder_input(wifi_reorder *reorder, wifi_reorder_pool *pool, uint16_t sequence, uint8_t *frame,
                            size_t length, uint64_t now, wifi_reorder_release release, void *context)
{
    sequence &= MASK;

    unsigned offset = ahead(sequence, reorder->start);

    // Behind the window: a frame released already, or given up.
    if(offset >= WIFI_SEQUENCES / 2) return WIFI_REORDER_OLD;

    // Past the window: it becomes its last frame, and what leaves the window is released.
    if(offset >= reorder->size)
    {
        advance(reorder, pool, (uint16_t)((sequence - reorder->size + 1) & MASK), release, context);
        release_run(reorder, pool, now, release, context);
        offset = ahead(sequence, reorder->start);
    }

    // The one waited for: released as it is, with those held after it.
    if(offset == 0)
    {
        reorder->start = (reorder->start + 1) & MASK;

        if(release) release(context, frame, length);

        release_run(reorder, pool, now, release, context);
        return WIFI_REORDER_RELEASED;
    }

    int8_t *slot = &reorder->slot[sequence % WIFI_BA_WINDOW];

    if(*slot >= 0) return WIFI_REORDER_DUPLICATE;

    int at = length <= WIFI_FRAME_MAX ? pool_take(pool) : -1;

    if(at < 0) return WIFI_REORDER_DROPPED;

    base_memcpy(pool->data[at], frame, length);
    pool->length[at] = (uint16_t)length;
    *slot            = (int8_t)at;

    // The first held: the frame missing is waited for from now.
    if(reorder->held++ == 0) reorder->since = now;

    return WIFI_REORDER_HELD;
}

unsigned wifi_reorder_move(wifi_reorder *reorder, wifi_reorder_pool *pool, uint16_t start, uint64_t now,
                           wifi_reorder_release release, void *context)
{
    start &= MASK;

    unsigned offset = ahead(start, reorder->start);

    if(offset == 0 || offset >= WIFI_SEQUENCES / 2) return 0;

    unsigned given_up = advance(reorder, pool, start, release, context);

    release_run(reorder, pool, now, release, context);
    return given_up;
}

unsigned wifi_reorder_expire(wifi_reorder *reorder, wifi_reorder_pool *pool, uint64_t now, uint64_t ms,
                             wifi_reorder_release release, void *context)
{
    if(!reorder->held || now - reorder->since < ms) return 0;

    // To the first frame held: those before it are given up.
    uint16_t first = reorder->start;

    while(reorder->slot[first % WIFI_BA_WINDOW] < 0) first = (first + 1) & MASK;

    unsigned given_up = advance(reorder, pool, first, release, context);

    release_run(reorder, pool, now, release, context);
    return given_up;
}

unsigned wifi_reorder_flush(wifi_reorder *reorder, wifi_reorder_pool *pool, wifi_reorder_release release, void *context)
{
    unsigned held = reorder->held;

    // Every place of the window, in order from its start.
    for(unsigned n = 0; n < WIFI_BA_WINDOW && reorder->held; n++)
    {
        uint16_t sequence = reorder->start;

        reorder->start = (reorder->start + 1) & MASK;
        release_held(reorder, pool, sequence, release, context);
    }

    return held;
}