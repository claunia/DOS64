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
 * @file rfcommlink.c
 * @brief RFCOMM in the kernel's Bluetooth layer (D383): rfcomm.c's sessions on L2CAP channels to PSM 3, and the DLCs
 * of bluetooth.h's interface.
 *
 * One session a BR/EDR connection, as RFCOMM allows between two devices: opened by DOS64 with its first DLC to the
 * device, or taken when the device opens PSM 3. A DLC asked for while the session's channel is being opened waits for
 * it. Server channels are listened on by number. The session's frames go through L2CAP's queue, which a DLC's data
 * leaves room in: a send that finds the controller's queue nearly full is refused as busy, and its owner told when
 * there is room again. Callbacks come from deferred work, as L2CAP's do; nothing here waits.
 */

#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>

#include "bluetooth.h"
#include "controller.h"
#include "core/log.h"
#include "dev/timer.h"
#include "mm/kheap.h"
#include "rfcomm.h"

#define SESSIONS 8
#define DLCS     32
#define TICK_MS  250
#define ROOM     4  ///< PDUs left free in the controller's queue for the sessions' own frames.

typedef struct
{
    bool           used;
    bool           ready;  ///< Its L2CAP channel is open, and the session set up on it.
    uint32_t       link;
    uint16_t       cid;
    rfcomm_session rfcomm;
} session;

typedef struct
{
    uint32_t             id;  ///< 0 for a free entry.
    session             *session;
    uint8_t              dlci;     ///< 0 while it waits for its session's channel.
    uint8_t              channel;  ///< The server channel.
    bool                 open;
    bool                 busy;  ///< A send was refused for room in the queue.
    const bt_rfcomm_ops *ops;
    void                *context;
} dlc_entry;

typedef struct
{
    const bt_rfcomm_ops *ops;
    void                *context;
} listener;

static session  *sessions[SESSIONS];
static dlc_entry dlcs[DLCS];
static listener  listeners[RFCOMM_CHANNEL_MAX + 1];
static uint32_t  next_id = 1;
static int       timer   = -1;

static const bt_channel_ops channel_ops;
static const rfcomm_ops     session_ops;

static session *session_of_link(uint32_t link)
{
    for(int i = 0; i < SESSIONS; i++)
        if(sessions[i] && sessions[i]->used && sessions[i]->link == link) return sessions[i];

    return NULL;
}

static session *session_of_channel(uint32_t link, uint16_t cid)
{
    for(int i = 0; i < SESSIONS; i++)
        if(sessions[i] && sessions[i]->used && sessions[i]->link == link && sessions[i]->cid == cid) return sessions[i];

    return NULL;
}

static dlc_entry *by_id(uint32_t id)
{
    for(int i = 0; i < DLCS; i++)
        if(id && dlcs[i].id == id) return &dlcs[i];

    return NULL;
}

static dlc_entry *by_dlci(const session *s, uint8_t dlci)
{
    for(int i = 0; i < DLCS; i++)
        if(dlcs[i].id && dlcs[i].session == s && dlcs[i].dlci == dlci) return &dlcs[i];

    return NULL;
}

static dlc_entry *new_entry(session *s, uint8_t channel, const bt_rfcomm_ops *ops, void *context)
{
    for(int i = 0; i < DLCS; i++)
        if(!dlcs[i].id)
        {
            dlcs[i] = (dlc_entry){.id = next_id++, .session = s, .channel = channel, .ops = ops, .context = context};

            if(!next_id) next_id = 1;

            return &dlcs[i];
        }

    return NULL;
}

static void tick(void *unused);

static void start_timer(void)
{
    if(timer < 0 && (timer = dos64k_timer_add(TICK_MS, tick, NULL)) < 0)
    {
        klog("bluetooth", "no timer for RFCOMM (error %d)", -timer);
        timer = -1;
    }
}

static session *new_session(uint32_t link, uint16_t cid)
{
    for(int i = 0; i < SESSIONS; i++)
    {
        if(!sessions[i] && !(sessions[i] = kzalloc(sizeof(session)))) return NULL;

        if(!sessions[i]->used)
        {
            session *s = sessions[i];

            s->used  = true;
            s->ready = false;
            s->link  = link;
            s->cid   = cid;
            start_timer();
            return s;
        }
    }

    return NULL;
}

/** A session gone: its DLCs told, its slot free. */
static void session_gone(session *s)
{
    s->rfcomm.now = timer_ticks();

    if(s->ready) rfcomm_down(&s->rfcomm);

    // Those still waiting for its channel.
    for(int i = 0; i < DLCS; i++)
        if(dlcs[i].id && dlcs[i].session == s)
        {
            dlc_entry e = dlcs[i];

            dlcs[i].id = 0;

            if(e.ops && e.ops->closed) e.ops->closed(e.context, e.id, RFCOMM_CLOSED_SESSION);
        }

    s->used  = false;
    s->ready = false;
}

/** The session's channel is open: RFCOMM set up on it, and the DLCs waiting asked for. */
static void session_ready(session *s, bool initiator)
{
    uint16_t psm, mtu = L2CAP_MTU_DEFAULT;

    bt_l2cap_channel_info(s->link, s->cid, &psm, &mtu);
    rfcomm_init(&s->rfcomm, initiator, mtu, &session_ops, s);
    s->rfcomm.now = timer_ticks();
    s->ready      = true;
    klog("bluetooth", "link %u: RFCOMM session %s (MTU %u)", s->link, initiator ? "started" : "taken", mtu);

    if(initiator) rfcomm_start(&s->rfcomm);

    for(int i = 0; i < DLCS; i++)
        if(dlcs[i].id && dlcs[i].session == s && !dlcs[i].dlci)
        {
            int dlci = rfcomm_open(&s->rfcomm, dlcs[i].channel, &dlcs[i]);

            if(dlci > 0)
            {
                dlcs[i].dlci = (uint8_t)dlci;
                continue;
            }

            dlc_entry e = dlcs[i];

            dlcs[i].id = 0;

            if(e.ops && e.ops->closed) e.ops->closed(e.context, e.id, RFCOMM_CLOSED_REFUSED);
        }
}

// ----- L2CAP's channel to PSM 3

static void channel_opened(void *context, uint32_t link, uint16_t cid)
{
    session *s = context;

    if(s)
    {
        // DOS64's own channel; unless the device opened its own first, which was taken instead.
        if(!s->used || s->link != link || s->cid != cid || s->ready)
        {
            bt_l2cap_close(link, cid);
            return;
        }

        session_ready(s, true);
        return;
    }

    // The device opens the session.
    s = session_of_link(link);

    if(s && s->ready)
    {
        bt_l2cap_close(link, cid);
        return;
    }

    if(s)
    {
        // Both at once: the device's channel taken, DOS64's closed as it opens; its DLCs are asked for on this one.
        s->cid = cid;
        session_ready(s, false);
        return;
    }

    if(!(s = new_session(link, cid)))
    {
        klog("bluetooth", "link %u: RFCOMM session refused: no room", link);
        bt_l2cap_close(link, cid);
        return;
    }

    session_ready(s, false);
}

static void channel_closed(void *context, uint32_t link, uint16_t cid, int reason)
{
    session *s = session_of_channel(link, cid);

    (void)context;

    if(!s) return;

    klog("bluetooth", "link %u: RFCOMM session's channel closed (%d)", link, reason);
    session_gone(s);
}

static void channel_received(void *context, uint32_t link, uint16_t cid, const uint8_t *data, size_t length)
{
    session *s = session_of_channel(link, cid);

    (void)context;

    if(!s || !s->ready) return;

    s->rfcomm.now = timer_ticks();
    rfcomm_input(&s->rfcomm, data, length);
}

static const bt_channel_ops channel_ops = {
    .opened = channel_opened, .closed = channel_closed, .received = channel_received};

// ----- The session's callbacks

static void session_send(void *context, rfcomm_session *r, const uint8_t *frame, size_t length)
{
    session *s = context;

    (void)r;

    if(bt_l2cap_send(s->link, s->cid, frame, length) < 0)
        klog("bluetooth", "link %u: RFCOMM frame of %u bytes lost: the queue is full", s->link, (unsigned)length);
}

static void session_event(void *context, rfcomm_session *r, uint8_t dlci, int what, int value, const uint8_t *data,
                          size_t length)
{
    session   *s = context;
    dlc_entry *e = dlci ? by_dlci(s, dlci) : NULL;

    (void)r;

    if(what == RFCOMM_EVENT_SESSION)
    {
        // Ended by either side: its channel closed, which frees it.
        klog("bluetooth", "link %u: RFCOMM session ended (%d)", s->link, value);
        bt_l2cap_close(s->link, s->cid);
        return;
    }

    if(!e) return;

    switch(what)
    {
        case RFCOMM_EVENT_OPENED:
            e->open = true;
            klog("bluetooth", "link %u: RFCOMM channel %u open (DLCI %u, %u bytes a frame)", s->link, e->channel, dlci,
                 value);

            if(e->ops && e->ops->opened) e->ops->opened(e->context, e->id, s->link, e->channel, (uint16_t)value);

            break;
        case RFCOMM_EVENT_CLOSED:
        {
            dlc_entry gone = *e;

            e->id = 0;
            klog("bluetooth", "link %u: RFCOMM channel %u closed (%d)", s->link, gone.channel, value);

            if(gone.ops && gone.ops->closed) gone.ops->closed(gone.context, gone.id, value);

            break;
        }
        case RFCOMM_EVENT_DATA:
            if(e->ops && e->ops->received) e->ops->received(e->context, e->id, data, length);

            break;
        case RFCOMM_EVENT_SENT:
            if(e->ops && e->ops->sent) e->ops->sent(e->context, e->id);

            break;
        case RFCOMM_EVENT_MODEM:
            if(e->ops && e->ops->modem) e->ops->modem(e->context, e->id, (uint8_t)value);

            break;
        default:
            break;
    }
}

static bool session_accept(void *context, rfcomm_session *r, uint8_t channel, rfcomm_dlc *d)
{
    session        *s = context;
    const listener *l = channel <= RFCOMM_CHANNEL_MAX ? &listeners[channel] : NULL;

    (void)r;

    if(!l || !l->ops) return false;

    dlc_entry *e = new_entry(s, channel, l->ops, l->context);

    if(!e) return false;

    e->dlci  = d->dlci;
    d->owner = e;
    return true;
}

static const rfcomm_ops session_ops = {.send = session_send, .event = session_event, .accept = session_accept};

// ----- Room in the queue, and the timeouts

/** Whether the controller of a connection has room in its queue for a DLC's data. */
static bool room(uint32_t link)
{
    bt_link_info info;

    if(!bt_link_info_get(link, &info)) return false;

    controller *c = bt_controller_at((uint64_t)info.controller);

    return c && c->tx_tail - c->tx_head + ROOM < BT_TX_SLOTS;
}

static void tick(void *unused)
{
    uint64_t now  = timer_ticks();
    bool     some = false;

    (void)unused;

    for(int i = 0; i < SESSIONS; i++)
    {
        session *s = sessions[i];

        if(!s || !s->used) continue;

        some = true;

        if(!s->ready) continue;

        s->rfcomm.now = now;
        rfcomm_timeouts(&s->rfcomm);
    }

    for(int i = 0; i < DLCS; i++)
        if(dlcs[i].id && dlcs[i].busy && dlcs[i].session && room(dlcs[i].session->link))
        {
            dlcs[i].busy = false;

            if(dlcs[i].ops && dlcs[i].ops->sent) dlcs[i].ops->sent(dlcs[i].context, dlcs[i].id);
        }

    if(!some && timer >= 0)
    {
        dos64k_timer_remove(timer);
        timer = -1;
    }
}

// ----- The interface

int bt_rfcomm_open(uint32_t link, uint8_t channel, const bt_rfcomm_ops *ops, void *context, uint32_t *dlc)
{
    bt_link_info info;

    if(!channel || channel > RFCOMM_CHANNEL_MAX || !ops || !dlc) return -DOS64_E_INVALID_PARAMETER;
    if(!bt_link_info_get(link, &info) || info.le) return -DOS64_E_NOT_CONNECTED;

    session *s     = session_of_link(link);
    bool     fresh = !s;

    if(fresh && !(s = new_session(link, 0))) return -DOS64_E_NO_MEMORY;

    dlc_entry *e = new_entry(s, channel, ops, context);

    if(!e)
    {
        if(fresh) s->used = false;

        return -DOS64_E_NO_MEMORY;
    }

    if(fresh && bt_l2cap_open(link, RFCOMM_PSM, &channel_ops, s, &s->cid) < 0)
    {
        e->id   = 0;
        s->used = false;
        return -DOS64_E_NOT_CONNECTED;
    }

    if(s->ready)
    {
        s->rfcomm.now = timer_ticks();

        int dlci = rfcomm_open(&s->rfcomm, channel, e);

        if(dlci <= 0)
        {
            e->id = 0;
            return -DOS64_E_ALREADY_ASSIGNED;
        }

        e->dlci = (uint8_t)dlci;
    }

    *dlc = e->id;
    return 0;
}

int bt_rfcomm_listen(uint8_t channel, const bt_rfcomm_ops *ops, void *context)
{
    if(channel > RFCOMM_CHANNEL_MAX || !ops) return -DOS64_E_INVALID_PARAMETER;

    for(int c = 1; !channel && c <= RFCOMM_CHANNEL_MAX; c++)
        if(!listeners[c].ops) channel = (uint8_t)c;

    if(!channel) return -DOS64_E_NO_MEMORY;
    if(listeners[channel].ops) return -DOS64_E_ALREADY_ASSIGNED;

    listeners[channel] = (listener){ops, context};
    return channel;
}

void bt_rfcomm_unlisten(uint8_t channel)
{
    if(channel && channel <= RFCOMM_CHANNEL_MAX) listeners[channel] = (listener){0};
}

void *bt_rfcomm_listener(uint8_t channel)
{ return channel && channel <= RFCOMM_CHANNEL_MAX && listeners[channel].ops ? listeners[channel].context : NULL; }

int bt_rfcomm_send(uint32_t dlc, const void *data, size_t length)
{
    dlc_entry *e = by_id(dlc);

    if(!e || !e->open || !e->session->ready) return -DOS64_E_NOT_CONNECTED;

    if(!room(e->session->link))
    {
        e->busy = true;
        return -DOS64_E_WOULD_BLOCK;
    }

    e->session->rfcomm.now = timer_ticks();

    switch(rfcomm_send(&e->session->rfcomm, e->dlci, data, length))
    {
        case 0:
            return 0;
        case RFCOMM_E_SIZE:
            return -DOS64_E_INVALID_DATA;
        case RFCOMM_E_BUSY:
            return -DOS64_E_WOULD_BLOCK;
        default:
            return -DOS64_E_NOT_CONNECTED;
    }
}

int bt_rfcomm_modem(uint32_t dlc, uint8_t signals)
{
    dlc_entry *e = by_id(dlc);

    if(!e || !e->open || rfcomm_modem(&e->session->rfcomm, e->dlci, signals) < 0) return -DOS64_E_NOT_CONNECTED;

    return 0;
}

int bt_rfcomm_close(uint32_t dlc)
{
    dlc_entry *e = by_id(dlc);

    if(!e) return -DOS64_E_NOT_CONNECTED;

    if(!e->dlci || !e->session->ready)
    {
        // Still waiting for its session's channel: given up at once.
        dlc_entry gone = *e;
        session  *s    = e->session;

        e->id = 0;

        if(gone.ops && gone.ops->closed) gone.ops->closed(gone.context, gone.id, RFCOMM_CLOSED_NORMAL);

        bool others = false;

        for(int i = 0; i < DLCS; i++) others |= dlcs[i].id && dlcs[i].session == s;

        if(!others && !s->ready && s->used) bt_l2cap_close(s->link, s->cid);

        return 0;
    }

    e->session->rfcomm.now = timer_ticks();
    rfcomm_close(&e->session->rfcomm, e->dlci);
    return 0;
}

bool bt_rfcomm_info(uint32_t dlc, uint32_t *link, uint8_t *channel, uint16_t *mtu)
{
    dlc_entry *e = by_id(dlc);

    if(!e || !e->open) return false;

    rfcomm_dlc *d = rfcomm_find(&e->session->rfcomm, e->dlci);

    if(link) *link = e->session->link;
    if(channel) *channel = e->channel;
    if(mtu) *mtu = d ? d->n1 : 0;

    return true;
}

void bt_rfcomm_init(void)
{
    if(bt_l2cap_listen(RFCOMM_PSM, false, &channel_ops, NULL)) klog("bluetooth", "RFCOMM's channel could not be taken");
}