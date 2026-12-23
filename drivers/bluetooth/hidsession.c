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
 * @file hidsession.c
 * @brief A BR/EDR HID device's session (D376): its record read, its channels opened, its devices made, as a state
 * machine.
 */

#include "hidsession.h"

void hids_init(hid_session *s, bool incoming) { *s = (hid_session){.state = HIDS_WAITING, .incoming = incoming}; }

static uint32_t channels_to_close(const hid_session *s)
{ return s->control != HIDS_CLOSED || s->interrupt != HIDS_CLOSED ? HIDS_DO_CLOSE : 0; }

/** The next step of opening: the device's own channels waited for, then the control one, then the interrupt one. */
static uint32_t next(hid_session *s, uint64_t now)
{
    if(s->state != HIDS_OPENING) return 0;

    if(s->control == HIDS_OPENED && s->interrupt == HIDS_OPENED)
    {
        s->state = HIDS_READY;
        return HIDS_DO_ATTACH;
    }

    if(s->control == HIDS_ASKED || s->interrupt == HIDS_ASKED) return 0;

    // A device that called opens them itself, the control channel first; what it has not opened in time, the host
    // does.
    if(s->incoming && now < s->wait_until) return 0;

    if(s->control == HIDS_CLOSED)
    {
        s->control = HIDS_ASKED;
        return HIDS_DO_OPEN_CONTROL;
    }

    s->interrupt = HIDS_ASKED;
    return HIDS_DO_OPEN_INTERRUPT;
}

uint32_t hids_encrypted(hid_session *s, uint64_t now)
{
    (void)now;

    if(s->state != HIDS_WAITING) return 0;

    s->state = HIDS_QUERYING;
    return HIDS_DO_QUERY;
}

uint32_t hids_queried(hid_session *s, bool hid, uint64_t now)
{
    if(s->state != HIDS_QUERYING) return 0;

    if(!hid)
    {
        // Nothing of HID's: what the device opened is closed, and a device that called is let go, as nothing else
        // takes it.
        s->state = HIDS_DONE;
        return channels_to_close(s) | (s->incoming ? HIDS_DO_DISCONNECT : 0);
    }

    s->state      = HIDS_OPENING;
    s->wait_until = now + HIDS_WAIT_MS;
    return next(s, now);
}

uint32_t hids_opened(hid_session *s, bool interrupt, uint64_t now)
{
    if(s->state == HIDS_DONE) return 0;

    if(interrupt)
        s->interrupt = HIDS_OPENED;
    else
        s->control = HIDS_OPENED;

    return next(s, now);
}

uint32_t hids_closed(hid_session *s, bool interrupt)
{
    uint8_t *channel = interrupt ? &s->interrupt : &s->control;

    if(*channel == HIDS_CLOSED || s->state == HIDS_DONE)
    {
        *channel = HIDS_CLOSED;
        return 0;
    }

    *channel = HIDS_CLOSED;

    // Before the record is read, a channel may come and go: nothing is made yet.
    if(s->state == HIDS_WAITING || s->state == HIDS_QUERYING) return 0;

    uint32_t actions = s->state == HIDS_READY ? HIDS_DO_DETACH : 0;

    s->state = HIDS_DONE;
    return actions | channels_to_close(s) | HIDS_DO_DISCONNECT;
}

uint32_t hids_tick(hid_session *s, uint64_t now) { return next(s, now); }

bool hids_ready(const hid_session *s) { return s->state == HIDS_READY; }

bool hids_holds(const hid_session *s) { return s->state != HIDS_DONE; }