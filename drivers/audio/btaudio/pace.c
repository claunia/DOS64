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
 * @file pace.c
 * @brief BTAUDIO.SYS's pace: the media packets due from the kernel's clock (D378).
 */

#include "pace.h"

void pace_start(pace *p, uint32_t rate, uint32_t unit, uint32_t lead_ms, uint32_t behind_ms, uint64_t now)
{
    p->rate    = rate;
    p->unit    = unit ? unit : 1;
    p->lead    = (uint32_t)((uint64_t)rate * lead_ms / 1000);
    p->behind  = (uint32_t)((uint64_t)rate * behind_ms / 1000);
    p->start   = now;
    p->done    = 0;
    p->dropped = 0;
}

/** The frames due by @p now: those of the time since the start, and the lead. */
static uint64_t target(const pace *p, uint64_t now)
{ return (now > p->start ? (now - p->start) * p->rate / 1000 : 0) + p->lead; }

unsigned pace_due(pace *p, uint64_t now, unsigned max, unsigned *drop)
{
    uint64_t want = target(p, now);

    *drop = 0;

    if(want <= p->done) return 0;

    uint64_t late = want - p->done;

    // So late that sending it all would only lengthen the delay: the packets past the lead are dropped.
    if(late > (uint64_t)p->lead + p->behind)
    {
        uint64_t dropped = (late - p->lead) / p->unit;

        *drop = dropped > 0xFFFFFFFFu ? 0xFFFFFFFFu : (unsigned)dropped;
        p->done += (uint64_t)*drop * p->unit;
        p->dropped += (uint64_t)*drop * p->unit;
        late = want - p->done;
    }

    uint64_t packets = late / p->unit;

    if(packets > max) packets = max;

    p->done += packets * p->unit;
    return (unsigned)packets;
}

uint32_t pace_wait(const pace *p, uint64_t now)
{
    uint64_t want = target(p, now), next = p->done + p->unit;

    if(want >= next) return 0;

    // The milliseconds until the clock reaches the next packet's last frame, rounded up.
    uint64_t frames = next - want;

    return (uint32_t)((frames * 1000 + p->rate - 1) / p->rate);
}