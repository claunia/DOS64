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
 * @file connection.c
 * @brief The Bluetooth layer's connections and L2CAP channels (D358, D370): connections made and taken, ACL data
 * cut and put together with the controller's buffers as flow control, and the profiles' interface to channels.
 *
 * The interrupt hands over ACL packets and the connections' events, which a ring keeps for deferred work, so that
 * L2CAP and the profiles' callbacks never run in an interrupt; it counts Number of Completed Packets itself, giving
 * the controller's buffers back. Nothing here waits: PDUs go into a queue that deferred work sends as the
 * controller's buffers free, cut into ACL packets, and commands that must not wait for the controller (to connect, to
 * disconnect, to answer a device) go into a queue that deferred work sends once the controller is not busy. So a
 * profile's callback may send, open and close as it likes.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>

#include "arch/cpu.h"
#include "bluetooth.h"
#include "controller.h"
#include "core/log.h"
#include "core/work.h"
#include "dev/timer.h"
#include "hidhost.h"
#include "iso.h"
#include "l2cap.h"
#include "mm/kheap.h"
#include "reconnect.h"
#include "sco.h"
#include "security.h"
#include "visible.h"

#define LINKS     16
#define LISTENERS 8
#define FIXED     8  ///< Fixed channels by CID: ATT's (4) and SMP's (6) are taken.
#define TICK_MS   250

#define BREDR_CONNECT_TIMEOUT 30000  ///< Past the page timeout, which ends a BR/EDR connection first.
#define LE_CONNECT_TIMEOUT    20000  ///< LE's connection has none of its own: cancelled then.
#define DISCONNECT_TIMEOUT    10000  ///< A Disconnection Complete waited for.

typedef enum
{
    LINK_FREE,
    LINK_CONNECTING,
    LINK_CONNECTED,
    LINK_DISCONNECTING,
    LINK_GONE,  ///< Being dropped: its owners are being told.
} link_state;

typedef struct
{
    link_state         state;
    uint32_t           id;
    int                slot;
    uint32_t           generation;  ///< Its controller's, as the connection was made.
    bool               le, incoming, central, cancelled;
    uint8_t            address_type;
    uint8_t            address[6];
    uint16_t           handle;
    uint16_t           outstanding;  ///< ACL packets the controller holds.
    uint64_t           deadline;
    hci_le_parameters  parameters;
    const bt_link_ops *ops;
    void              *context;
    l2cap_link        *l2cap;
} link;

typedef struct
{
    uint16_t              psm;
    bool                  le;
    const bt_channel_ops *ops;
    void                 *context;
} listener;

typedef struct
{
    const bt_channel_ops *ops;
    void                 *context;
} fixed_channel;

static link               links[LINKS];
static listener           listeners[LISTENERS];
static fixed_channel      fixed[FIXED];
static const bt_link_ops *incoming_ops;
static void              *incoming_context;
static uint32_t           next_link = 1;
static int                timer     = -1;

static void tx_pump(void *argument);
static void rx_work(void *argument);

static void address_text(const uint8_t address[6], char out[18])
{
    base_snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X", address[5], address[4], address[3], address[2], address[1],
                  address[0]);
}

static link *by_id(uint32_t id)
{
    if(!id) return NULL;

    for(int i = 0; i < LINKS; i++)
        if(links[i].state != LINK_FREE && links[i].id == id) return &links[i];

    return NULL;
}

static link *by_handle(int slot, uint16_t handle)
{
    for(int i = 0; i < LINKS; i++)
        if((links[i].state == LINK_CONNECTED || links[i].state == LINK_DISCONNECTING) && links[i].slot == slot &&
           links[i].handle == handle)
            return &links[i];

    return NULL;
}

static link *by_address(int slot, const uint8_t address[6], bool le)
{
    for(int i = 0; i < LINKS; i++)
        if(links[i].state != LINK_FREE && links[i].state != LINK_GONE && links[i].slot == slot && links[i].le == le &&
           !base_memcmp(links[i].address, address, 6))
            return &links[i];

    return NULL;
}

static controller *controller_of(const link *l)
{
    controller *c = &bt_controllers[l->slot];

    return c->used && !c->gone && c->generation == l->generation ? c : NULL;
}

// ----- Commands that must not wait

/** Queues a command, sent once the controller is free: false when the queue is full. */
static bool queue_command_done(controller *c, uint16_t opcode, const void *parameters, uint8_t length, uint32_t link_id,
                               bt_command_done done, uint64_t cookie)
{
    if(c->queued_tail - c->queued_head >= BT_QUEUED_MAX || length > BT_QUEUED_PARAMS)
    {
        klog("bluetooth", "%s: command %04x dropped: the queue is full", c->name, opcode);
        return false;
    }

    bt_queued_command *q = &c->queued[c->queued_tail % BT_QUEUED_MAX];

    q->opcode = opcode;
    q->length = length;
    q->link   = link_id;
    q->done   = done;
    q->cookie = cookie;
    base_memcpy(q->parameters, parameters, length);
    c->queued_tail++;

    if(!c->queued_queued)
    {
        c->queued_queued = true;

        if(!work_defer(bt_send_queued, c)) c->queued_queued = false;
    }

    return true;
}

static bool queue_command(controller *c, uint16_t opcode, const void *parameters, uint8_t length, uint32_t link_id)
{ return queue_command_done(c, opcode, parameters, length, link_id, NULL, 0); }

bool bt_queue_command(controller *c, uint16_t opcode, const void *parameters, uint8_t length, uint32_t link_id)
{ return queue_command(c, opcode, parameters, length, link_id); }

bool bt_queue_command_done(controller *c, uint16_t opcode, const void *parameters, uint8_t length, bt_command_done done,
                           uint64_t cookie)
{ return queue_command_done(c, opcode, parameters, length, 0, done, cookie); }

static void start_timer(void);
static void drop(link *l, uint8_t reason);

/** A connection that could not be made: its owner told, its entry freed. */
static void failed(link *l, int status)
{
    controller *c = &bt_controllers[l->slot];
    char        address[18];

    address_text(l->address, address);
    klog("bluetooth", "%s: connecting to %s failed: error %02x", c->name, address, status & 0xFF);

    if(c->connecting == l->id) c->connecting = 0;

    const bt_link_ops *ops     = l->ops;
    void              *context = l->context;
    uint32_t           id      = l->id;

    l->state = LINK_FREE;

    if(ops && ops->connected) ops->connected(context, id, status ? status : -1);
}

/** A queued command the controller refused, or that had no answer. */
static void command_failed(controller *c, const bt_queued_command *q, int status)
{
    link *l = by_id(q->link);

    klog("bluetooth", "%s: command %04x failed: %d", c->name, q->opcode, status);

    // A synchronous link's (D383).
    if(q->link & BT_SCO_ID)
    {
        bt_sco_command_failed(c, q->opcode, q->link, status);
        return;
    }

    if(!l) return;

    switch(q->opcode)
    {
        case HCI_CREATE_CONNECTION:
        case HCI_LE_CREATE_CONNECTION:
        case HCI_LE_EXTENDED_CREATE_CONNECTION:
        case HCI_ACCEPT_CONNECTION_REQUEST:
            if(l->state == LINK_CONNECTING) failed(l, status);
            break;
        case HCI_DISCONNECT:
            // A connection the controller no longer knows is gone already.
            if(status == HCI_ERROR_UNKNOWN_CONNECTION) drop(l, HCI_ERROR_LOCAL_HOST);
            break;
        default:
            break;
    }
}

void bt_send_queued(void *argument)
{
    controller *c = argument;

    c->queued_queued = false;

    if(!c->used || c->gone || c->busy || c->state != DOS64_BLUETOOTH_ON) return;

    uint32_t generation = c->generation;

    c->busy = true;

    while(c->queued_head != c->queued_tail && c->generation == generation)
    {
        bt_queued_command q = c->queued[c->queued_head % BT_QUEUED_MAX];

        c->queued_head++;

        uint8_t reply[BT_ANSWER_MAX];
        int     status = bt_command(c, q.opcode, q.parameters, q.length, q.done ? reply : NULL, sizeof(reply), 2000);

        if(c->generation != generation) break;

        if(q.done)
            q.done(c, q.opcode, q.parameters, q.length, status, reply,
                   status >= 0 && c->answer_length < sizeof(reply) ? c->answer_length
                   : status >= 0                                   ? sizeof(reply)
                                                                   : 0,
                   q.cookie);
        else if(status)
            command_failed(c, &q, status);
    }

    if(c->generation == generation) bt_release(c);
}

// ----- Sending

static void defer_tx(controller *c)
{
    if(c->tx_queued) return;

    c->tx_queued = true;

    if(!work_defer(tx_pump, c)) c->tx_queued = false;
}

void bt_tx_kick(controller *c) { defer_tx(c); }

/** Sends what the controller's buffers take of the PDUs queued, cut into ACL packets. */
static void tx_pump(void *argument)
{
    controller *c = argument;

    c->tx_queued = false;

    // Not twice at once: the transport waits, and the work run meanwhile may queue more, which this loop sends.
    if(!c->used || c->gone || c->tx_running) return;

    uint32_t generation = c->generation;

    c->tx_running = true;

    // The isochronous channels' first: their data is late once its interval has gone.
    bt_iso_pump(c);

    while(c->tx_head != c->tx_tail && c->generation == generation)
    {
        bt_tx_slot *t = &c->tx[c->tx_head % BT_TX_SLOTS];
        link       *l = by_id(t->link);

        if(!l || l->state == LINK_GONE || t->sent >= t->length)
        {
            c->tx_head++;
            continue;
        }

        bool               shared = !t->le || !c->le_packets;
        volatile uint16_t *pool   = shared ? &c->acl_free : &c->le_free;
        size_t             mtu    = shared ? c->acl_mtu : c->le_mtu;
        uint64_t           flags  = cpu_save_flags_and_disable();

        if(!*pool)
        {
            cpu_restore_flags(flags);
            break;
        }

        (*pool)--;
        l->outstanding++;
        cpu_restore_flags(flags);

        uint8_t  packet[HCI_ACL_HEADER + L2CAP_PDU_MAX];
        size_t   take = l2cap_fragment(packet, t->handle, t->le, t->pdu, t->length, t->sent, mtu);
        uint32_t at   = c->tx_head;

        t->sent += (uint16_t)take;

        if(c->transport.send(c->transport.context, HCI_ACL_PACKET, packet, HCI_ACL_HEADER + take) < 0)
        {
            if(c->generation != generation) break;

            // Not sent: the buffer is the controller's still, and the PDU is lost.
            flags = cpu_save_flags_and_disable();
            (*pool)++;

            if(l->outstanding) l->outstanding--;

            cpu_restore_flags(flags);
            t->sent = t->length;
            c->tx_dropped++;
        }

        // Unless the queue was emptied meanwhile, as the controller was reset.
        if(t->sent >= t->length && c->tx_head == at) c->tx_head++;

        if(c->generation == generation && bt_iso_pending(c)) bt_iso_pump(c);
    }

    if(c->generation == generation && bt_iso_pending(c)) bt_iso_pump(c);

    if(c->generation == generation) c->tx_running = false;
}

/** l2cap_ops.send: queues a PDU. */
static void l2cap_send_pdu(void *context, l2cap_link *l2, const uint8_t *pdu, size_t length)
{
    link       *l = context;
    controller *c = controller_of(l);

    (void)l2;

    if(!c || l->state != LINK_CONNECTED || length > L2CAP_PDU_MAX) return;

    if(c->tx_tail - c->tx_head >= BT_TX_SLOTS)
    {
        c->tx_dropped++;
        klog("bluetooth", "%s: PDU dropped: the queue is full", c->name);
        return;
    }

    bt_tx_slot *t = &c->tx[c->tx_tail % BT_TX_SLOTS];

    t->link   = l->id;
    t->handle = l->handle;
    t->le     = l->le;
    t->length = (uint16_t)length;
    t->sent   = 0;
    base_memcpy(t->pdu, pdu, length);
    c->tx_tail++;
    defer_tx(c);
}

static uint32_t tx_room(const controller *c) { return BT_TX_SLOTS - (c->tx_tail - c->tx_head); }

// ----- L2CAP's events

static void l2cap_event(void *context, l2cap_link *l2, l2cap_channel *channel, uint16_t cid, int what, int value,
                        const uint8_t *data, size_t length)
{
    link       *l = context;
    controller *c = &bt_controllers[l->slot];

    if(!channel)
    {
        if(what == L2CAP_EVENT_DATA && cid < FIXED && fixed[cid].ops && fixed[cid].ops->received)
            fixed[cid].ops->received(fixed[cid].context, l->id, cid, data, length);
        else if(what == L2CAP_EVENT_ECHO && l->ops && l->ops->echo)
            l->ops->echo(l->context, l->id, value, data, length);
        else if(what == L2CAP_EVENT_INFO)
            klog("bluetooth", "%s: link %u: L2CAP features %08x, fixed channels %llx", c->name, l->id, l2->features,
                 (unsigned long long)l2->fixed_channels);

        return;
    }

    const bt_channel_ops *ops   = channel->owner;
    void                 *owner = channel->owner_context;

    switch(what)
    {
        case L2CAP_EVENT_OPENED:
            klog("bluetooth", "%s: link %u: channel %04x open to PSM %04x (theirs %04x, MTU %u out, %u in)", c->name,
                 l->id, cid, channel->psm, channel->remote_cid, channel->remote_mtu, channel->local_mtu);

            if(ops && ops->opened) ops->opened(owner, l->id, cid);

            break;
        case L2CAP_EVENT_CLOSED:
            klog("bluetooth", "%s: link %u: channel %04x to PSM %04x closed (%d)", c->name, l->id, cid, channel->psm,
                 value);

            if(ops && ops->closed) ops->closed(owner, l->id, cid, value);

            break;
        case L2CAP_EVENT_DATA:
            if(ops && ops->received) ops->received(owner, l->id, cid, data, length);

            break;
        case L2CAP_EVENT_SENT:
            if(ops && ops->sent) ops->sent(owner, l->id, cid);

            break;
        default:
            break;
    }
}

static bool l2cap_accept(void *context, l2cap_link *l2, l2cap_channel *channel)
{
    for(int i = 0; i < LISTENERS; i++)
        if(listeners[i].ops && listeners[i].psm == channel->psm && listeners[i].le == l2->le)
        {
            channel->owner         = listeners[i].ops;
            channel->owner_context = listeners[i].context;
            return true;
        }

    (void)context;
    return false;
}

static bool l2cap_parameters(void *context, l2cap_link *l2, const hci_le_parameters *p)
{
    link       *l = context;
    controller *c = controller_of(l);
    uint8_t     parameters[14];

    (void)l2;

    if(!c) return false;

    klog("bluetooth", "%s: link %u asks for intervals %u to %u, latency %u, timeout %u", c->name, l->id,
         p->interval_min, p->interval_max, p->latency, p->timeout);
    hci_le_connection_update(parameters, l->handle, p);
    return queue_command(c, HCI_LE_CONNECTION_UPDATE, parameters, sizeof(parameters), l->id);
}

static const l2cap_ops link_ops = {
    .send = l2cap_send_pdu, .event = l2cap_event, .accept = l2cap_accept, .parameters = l2cap_parameters};

// ----- Connections made and taken

/** Drops a connection: its channels closed, its owners told, its PDUs and buffers given up. */
static void drop(link *l, uint8_t reason)
{
    if(l->state == LINK_FREE || l->state == LINK_GONE) return;

    controller *c         = controller_of(l);
    bool        connected = l->state == LINK_CONNECTED || l->state == LINK_DISCONNECTING;

    if(!connected)
    {
        failed(l, reason);
        return;
    }

    l->state = LINK_GONE;

    if(c)
    {
        // The packets it held are the controller's to forget (volume 4, part E, 4.3).
        uint64_t flags = cpu_save_flags_and_disable();
        bool     le    = l->le && c->le_packets;

        if(le)
            c->le_free =
                (uint16_t)(c->le_free + l->outstanding > c->le_packets ? c->le_packets : c->le_free + l->outstanding);
        else
            c->acl_free = (uint16_t)(c->acl_free + l->outstanding > c->acl_packets ? c->acl_packets
                                                                                   : c->acl_free + l->outstanding);

        l->outstanding = 0;
        cpu_restore_flags(flags);

        for(uint32_t i = c->tx_head; i != c->tx_tail; i++)
            if(c->tx[i % BT_TX_SLOTS].link == l->id) c->tx[i % BT_TX_SLOTS].link = 0;

        klog("bluetooth", "%s: link %u disconnected (reason %02x)", c->name, l->id, reason);
    }

    if(l->l2cap)
    {
        l->l2cap->now = timer_ticks();
        l2cap_link_down(l->l2cap);
    }

    bt_sco_link_down(l->id);
    bt_security_link_down(l->id, reason);
    bt_hid_link_down(l->id);

    if(l->le)
        for(int cid = 0; cid < FIXED; cid++)
            if(fixed[cid].ops && fixed[cid].ops->closed)
                fixed[cid].ops->closed(fixed[cid].context, l->id, (uint16_t)cid, L2CAP_CLOSED_LINK);

    if(l->ops && l->ops->disconnected) l->ops->disconnected(l->context, l->id, reason);

    kfree(l->l2cap);
    l->l2cap = NULL;
    l->state = LINK_FREE;

    if(c) defer_tx(c);
}

/** A connection made: its L2CAP started, its owners told. */
static void made(controller *c, link *l, const hci_connection *e)
{
    l->l2cap = kzalloc(sizeof(*l->l2cap));

    if(!l->l2cap)
    {
        uint8_t parameters[3];

        klog("bluetooth", "%s: no memory for a connection's L2CAP", c->name);
        hci_disconnect(parameters, e->handle, HCI_ERROR_LIMITED_RESOURCES);
        queue_command(c, HCI_DISCONNECT, parameters, sizeof(parameters), 0);
        failed(l, HCI_ERROR_LIMITED_RESOURCES);
        return;
    }

    char address[18];

    l->handle       = e->handle;
    l->state        = LINK_CONNECTED;
    l->address_type = e->le ? e->address_type : BT_ADDRESS_BREDR;
    l->deadline     = 0;

    if(e->le)
    {
        l->central    = e->role == HCI_ROLE_CENTRAL;
        l->parameters = e->parameters;
    }

    if(c->connecting == l->id) c->connecting = 0;

    address_text(l->address, address);

    if(l->le)
        klog("bluetooth", "%s: link %u: connected to %s (LE, handle %03x, %s, interval %u, latency %u, timeout %u)",
             c->name, l->id, address, l->handle, l->central ? "central" : "peripheral", e->parameters.interval_max,
             e->parameters.latency, e->parameters.timeout);
    else
        klog("bluetooth", "%s: link %u: connected to %s (BR/EDR, handle %03x%s)", c->name, l->id, address, l->handle,
             l->incoming ? ", called us" : "");

    l2cap_link_init(l->l2cap, l->handle, l->le, l->central, &link_ops, l);
    l->l2cap->now = timer_ticks();
    l2cap_start(l->l2cap);

    if(l->ops && l->ops->connected) l->ops->connected(l->context, l->id, 0);

    if(l->le && l->state == LINK_CONNECTED)
        for(int cid = 0; cid < FIXED; cid++)
            if(fixed[cid].ops && fixed[cid].ops->opened)
                fixed[cid].ops->opened(fixed[cid].context, l->id, (uint16_t)cid);

    // A paired device's connection is encrypted with its keys, and one without a name asked for it.
    if(l->state == LINK_CONNECTED) bt_security_link_up(l->id);
    if(l->state == LINK_CONNECTED) bt_listen_link_up(l->id);
}

static link *allocate(controller *c, const uint8_t address[6], uint8_t address_type, const bt_link_ops *ops,
                      void *context)
{
    for(int i = 0; i < LINKS; i++)
        if(links[i].state == LINK_FREE)
        {
            link *l = &links[i];

            base_memset(l, 0, sizeof(*l));
            l->state        = LINK_CONNECTING;
            l->id           = next_link++;
            l->slot         = (int)(c - bt_controllers);
            l->generation   = c->generation;
            l->le           = address_type != BT_ADDRESS_BREDR;
            l->central      = true;
            l->address_type = address_type;
            l->ops          = ops;
            l->context      = context;
            base_memcpy(l->address, address, 6);

            if(!next_link) next_link = 1;

            start_timer();
            return l;
        }

    return NULL;
}

static void connection_complete(controller *c, const hci_connection *e)
{
    int   slot = (int)(c - bt_controllers);
    link *l    = NULL;

    if(!e->le && e->link_type != HCI_LINK_ACL) return;

    if(e->le && !e->status && e->role == HCI_ROLE_PERIPHERAL)
    {
        // A central connected to DOS64's advertising, while DOS64 is visible (visible.c): answered as BR/EDR's calls.
        if(incoming_ops && bt_visible(c) &&
           (l = allocate(c, e->address, e->address_type, incoming_ops, incoming_context)))
            l->incoming = true;
    }
    else if(e->le)
    {
        // One LE connection is made at a time; a cancelled one ends with no address.
        l = by_id(c->connecting);

        if(l && (!l->le || l->state != LINK_CONNECTING)) l = NULL;
    }
    else
    {
        l = by_address(slot, e->address, false);

        if(l && l->state != LINK_CONNECTING) l = NULL;
    }

    if(!l)
    {
        // Nobody asked for it: let go.
        if(!e->status)
        {
            uint8_t parameters[3];

            hci_disconnect(parameters, e->handle, HCI_ERROR_REMOTE_USER);
            queue_command(c, HCI_DISCONNECT, parameters, sizeof(parameters), 0);
        }

        return;
    }

    if(e->status)
    {
        failed(l, e->status);
        return;
    }

    made(c, l, e);

    // Given up while it was being made.
    if(l->cancelled && l->state == LINK_CONNECTED) bt_disconnect(l->id, HCI_ERROR_REMOTE_USER);
}

static void connection_request(controller *c, const uint8_t *event, size_t length)
{
    uint8_t  address[6], link_type, parameters[7];
    uint32_t device_class;

    if(!hci_connection_request(event, length, address, &device_class, &link_type)) return;

    // A synchronous link the device sets up on its connection (D383).
    if(bt_sco_request(c, address, link_type)) return;

    int   index  = bt_controller_index(c);
    bool  accept = link_type == HCI_LINK_ACL && incoming_ops && incoming_ops->accept &&
                   !by_address((int)(c - bt_controllers), address, false) &&
                   incoming_ops->accept(incoming_context, index, address, device_class);
    link *l      = accept ? allocate(c, address, BT_ADDRESS_BREDR, incoming_ops, incoming_context) : NULL;

    base_memcpy(parameters, address, 6);

    if(!l)
    {
        parameters[6] = link_type == HCI_LINK_ACL ? HCI_ERROR_UNACCEPTABLE_ADDRESS : HCI_ERROR_LIMITED_RESOURCES;
        queue_command(c, HCI_REJECT_CONNECTION_REQUEST, parameters, 7, 0);
        return;
    }

    // DOS64 stays the peripheral, the device that called the central, unless it has another connection already and
    // can switch roles: then it asks to be the central, so as not to be the peripheral of several piconets.
    int others = 0;

    for(int i = 0; i < LINKS; i++)
        if(links[i].state == LINK_CONNECTED && links[i].slot == (int)(c - bt_controllers) && !links[i].le) others++;

    l->incoming   = true;
    l->central    = false;
    l->deadline   = timer_ticks() + BREDR_CONNECT_TIMEOUT;
    parameters[6] = bt_reconnect_role(HCI_FEATURE_ROLE_SWITCH(c->features), others);
    queue_command(c, HCI_ACCEPT_CONNECTION_REQUEST, parameters, 7, l->id);
}

/** A connection's event, or its ACL data, in deferred work. */
static void handle(controller *c, const bt_rx_slot *r)
{
    int slot = (int)(c - bt_controllers);

    if(r->type == HCI_ACL_PACKET)
    {
        uint16_t       handle;
        uint8_t        boundary;
        const uint8_t *data;
        size_t         length;

        if(!hci_acl_parse(r->data, r->length, &handle, &boundary, &data, &length)) return;

        link *l = by_handle(slot, handle);

        if(!l || !l->l2cap) return;

        l->l2cap->now = timer_ticks();
        l2cap_acl_in(l->l2cap, boundary, data, length);
        return;
    }

    const uint8_t *p = r->data;
    hci_connection e;
    uint8_t        status, reason, role, address[6];
    uint16_t       handle;

    switch(p[0])
    {
        case HCI_EV_CONNECTION_COMPLETE:
            if(hci_connection_complete(p, r->length, &e)) connection_complete(c, &e);
            break;
        case HCI_EV_DISCONNECTION_COMPLETE:
            if(hci_disconnection_complete(p, r->length, &status, &handle, &reason) && !status)
            {
                link *l = by_handle(slot, handle);

                if(l)
                    drop(l, reason);
                else
                    // Not an ACL link: one of LE's CISes, or a SCO link.
                    if(!bt_iso_disconnected(c, p, r->length, handle)) bt_sco_disconnected(c, handle, reason);
            }
            break;
        case HCI_EV_SYNC_CONNECTION_COMPLETE:
        case HCI_EV_SYNC_CONNECTION_CHANGED:
            bt_sco_event(c, p, r->length);
            break;
        case HCI_EV_CONNECTION_REQUEST:
            connection_request(c, p, r->length);
            break;
        case HCI_EV_ROLE_CHANGE:
            if(hci_role_change(p, r->length, &status, address, &role) && !status)
            {
                link *l = by_address(slot, address, false);

                if(l) l->central = role == HCI_ROLE_CENTRAL;
            }
            break;
        case HCI_EV_LE_META:
        {
            hci_le_parameters parameters;

            if(hci_connection_complete(p, r->length, &e))
                connection_complete(c, &e);
            else if(bt_iso_wants(p, r->length))
                bt_iso_event(c, p, r->length);
            else if(hci_le_connection_update_complete(p, r->length, &status, &handle, &parameters))
            {
                link *l = by_handle(slot, handle);

                if(l && !status)
                {
                    l->parameters = parameters;
                    klog("bluetooth", "%s: link %u: interval %u, latency %u, timeout %u", c->name, l->id,
                         parameters.interval_max, parameters.latency, parameters.timeout);
                }
            }
            else if(hci_le_parameter_request(p, r->length, &handle, &parameters))
            {
                uint8_t reply[14];

                // Asked by the peripheral through the link layer: taken when the specification allows them.
                if(hci_le_parameters_valid(&parameters))
                {
                    hci_le_connection_update(reply, handle, &parameters);
                    queue_command(c, HCI_LE_PARAMETER_REQUEST_REPLY, reply, sizeof(reply), 0);
                }
                else
                {
                    reply[0] = (uint8_t)handle;
                    reply[1] = (uint8_t)(handle >> 8);
                    reply[2] = HCI_ERROR_UNACCEPTABLE_PARAMETERS;
                    queue_command(c, HCI_LE_PARAMETER_REQUEST_NEGATIVE_REPLY, reply, 3, 0);
                }
            }
            else
                bt_security_event(c, p, r->length);  // LE's Long Term Key Request.

            break;
        }
        default:
            // Pairing's and encryption's events.
            bt_security_event(c, p, r->length);
            break;
    }
}

static void rx_work(void *argument)
{
    controller *c = argument;

    c->rx_queued = false;

    if(!c->used || c->gone) return;

    // Taken in place: the interrupt fills a slot only once its head has moved past it.
    while(c->rx_head != c->rx_tail)
    {
        handle(c, &c->rx[c->rx_head % BT_RX_SLOTS]);
        c->rx_head++;
    }
}

bool bt_connections_receive(controller *c, uint8_t type, const uint8_t *p, size_t length)
{
    if(type == HCI_EVENT_PACKET)
    {
        if(length < 3) return false;

        if(p[0] == HCI_EV_COMPLETED_PACKETS)
        {
            uint16_t handles[16], counts[16];
            int      n    = hci_completed_packets(p, length, handles, counts, 16);
            int      slot = (int)(c - bt_controllers);

            for(int i = 0; i < n; i++)
            {
                link *l = by_handle(slot, handles[i]);

                // A connection gone gave its buffers back already; a CIS's are the ISO buffers.
                if(!l)
                {
                    bt_iso_completed(c, handles[i], counts[i]);
                    continue;
                }

                uint16_t done = counts[i] < l->outstanding ? counts[i] : l->outstanding;
                bool     le   = l->le && c->le_packets;

                l->outstanding = (uint16_t)(l->outstanding - done);

                if(le)
                    c->le_free = (uint16_t)(c->le_free + done > c->le_packets ? c->le_packets : c->le_free + done);
                else
                    c->acl_free = (uint16_t)(c->acl_free + done > c->acl_packets ? c->acl_packets : c->acl_free + done);
            }

            if(c->tx_head != c->tx_tail || bt_iso_pending(c)) defer_tx(c);

            return true;
        }

        bool mine = p[0] == HCI_EV_CONNECTION_COMPLETE || p[0] == HCI_EV_DISCONNECTION_COMPLETE ||
                    p[0] == HCI_EV_CONNECTION_REQUEST || p[0] == HCI_EV_ROLE_CHANGE || bt_sco_wants(p, length) ||
                    (p[0] == HCI_EV_LE_META &&
                     (p[2] == HCI_LE_EV_CONNECTION_COMPLETE || p[2] == HCI_LE_EV_ENHANCED_CONNECTION_COMPLETE ||
                      p[2] == HCI_LE_EV_CONNECTION_UPDATE || p[2] == HCI_LE_EV_PARAMETER_REQUEST)) ||
                    bt_iso_wants(p, length) || bt_security_wants(p, length);

        if(!mine) return false;
    }
    else if(type == HCI_SCO_PACKET)
    {
        // A synchronous link's data goes to its owner from here, at the stream's pace (D383).
        bt_sco_receive(c, p, length);
        return true;
    }
    else if(type != HCI_ACL_PACKET)
        return false;
    else if(bt_iso_receive(c, p, length))
        return true;  // A CIS's ISO data, which comes on the bulk endpoint too.

    if(length > HCI_ACL_MAX) return true;

    if(c->rx_tail - c->rx_head >= BT_RX_SLOTS)
    {
        c->rx_dropped++;
        return true;
    }

    bt_rx_slot *r = &c->rx[c->rx_tail % BT_RX_SLOTS];

    r->type   = type;
    r->length = (uint16_t)length;
    base_memcpy(r->data, p, length);
    c->rx_tail++;

    if(!c->rx_queued)
    {
        c->rx_queued = true;

        if(!work_defer(rx_work, c)) c->rx_queued = false;
    }

    return true;
}

// ----- The controller's side

void bt_connections_start(controller *c)
{
    uint8_t r[BT_ANSWER_MAX];

    c->acl_mtu = c->acl_packets = c->le_mtu = c->le_packets = 0;
    c->acl_free = c->le_free = 0;
    base_memset(c->commands, 0, sizeof(c->commands));

    if(bt_command_ok(c, "reading the supported commands", HCI_READ_LOCAL_COMMANDS, NULL, 0, r, 64))
        base_memcpy(c->commands, r, 64);

    base_memset(r, 0, sizeof(r));

    c->sco_mtu     = 0;
    c->sco_packets = 0;

    if(bt_command_ok(c, "reading the buffers", HCI_READ_BUFFER_SIZE, NULL, 0, r, 7))
    {
        hci_buffer_size(r, 7, &c->acl_mtu, &c->acl_packets);
        hci_sco_buffer_size(r, 7, &c->sco_mtu, &c->sco_packets);
    }

    base_memset(r, 0, sizeof(r));

    if(c->le && bt_command_ok(c, "reading LE's buffers", HCI_LE_READ_BUFFER_SIZE, NULL, 0, r, 3))
        hci_le_buffer_size(r, 3, &c->le_mtu, &c->le_packets);

    // An ACL packet longer than a PDU is never needed.
    if(c->acl_mtu > L2CAP_PDU_MAX) c->acl_mtu = L2CAP_PDU_MAX;
    if(c->le_mtu > L2CAP_PDU_MAX) c->le_mtu = L2CAP_PDU_MAX;

    c->acl_free = c->acl_packets;
    c->le_free  = c->le_packets;

    if(c->bredr)
    {
        const uint8_t timeout[] = {(uint8_t)HCI_PAGE_TIMEOUT, (uint8_t)(HCI_PAGE_TIMEOUT >> 8)};

        bt_command_ok(c, "setting the page timeout", HCI_WRITE_PAGE_TIMEOUT, timeout, 2, NULL, 0);
    }

    klog("bluetooth", "%s: ACL buffers: %u of %u bytes; LE's: %u of %u bytes%s; SCO's: %u of %u bytes", c->name,
         c->acl_packets, c->acl_mtu, c->le_packets, c->le_mtu, c->le && !c->le_packets ? " (BR/EDR's shared)" : "",
         c->sco_packets, c->sco_mtu);

    bt_iso_start(c);
}

void bt_connections_reset(controller *c)
{
    int slot = (int)(c - bt_controllers);

    bt_sco_reset(c);

    for(int i = 0; i < LINKS; i++)
        if(links[i].state != LINK_FREE && links[i].slot == slot) drop(&links[i], HCI_ERROR_LOCAL_HOST);

    // The queued commands whose result someone waits for are told they were not sent.
    while(c->queued_head != c->queued_tail)
    {
        bt_queued_command q = c->queued[c->queued_head % BT_QUEUED_MAX];

        c->queued_head++;

        if(q.done) q.done(c, q.opcode, q.parameters, q.length, -1, NULL, 0, q.cookie);
    }

    uint64_t flags = cpu_save_flags_and_disable();

    c->rx_head     = c->rx_tail;
    c->tx_head     = c->tx_tail;
    c->queued_head = c->queued_tail;
    c->connecting  = 0;
    cpu_restore_flags(flags);
    bt_iso_reset(c);
}

void bt_connections_gone(void *unused)
{
    (void)unused;

    for(int i = 0; i < LINKS; i++)
        if(links[i].state != LINK_FREE && !controller_of(&links[i])) drop(&links[i], HCI_ERROR_CONNECTION_TIMEOUT);
}

// ----- Timeouts

static void tick(void *context)
{
    (void)context;

    uint64_t now  = timer_ticks();
    bool     some = false;

    for(int i = 0; i < LINKS; i++)
    {
        link       *l = &links[i];
        controller *c = l->state != LINK_FREE ? controller_of(l) : NULL;

        if(l->state == LINK_FREE) continue;

        some = true;

        if(!c)
        {
            drop(l, HCI_ERROR_CONNECTION_TIMEOUT);
            continue;
        }

        if(l->state == LINK_CONNECTED && l->l2cap)
        {
            l->l2cap->now = now;
            l2cap_timeouts(l->l2cap);
            continue;
        }

        if(!l->deadline || now < l->deadline) continue;

        l->deadline = 0;

        if(l->state == LINK_DISCONNECTING)
            drop(l, HCI_ERROR_CONNECTION_TIMEOUT);
        else if(l->state == LINK_CONNECTING && !l->cancelled)
        {
            // The controller ends it with its Connection Complete, cancelled.
            l->cancelled = true;
            l->deadline  = now + DISCONNECT_TIMEOUT;

            if(l->le)
                queue_command(c, HCI_LE_CREATE_CONNECTION_CANCEL, NULL, 0, 0);
            else if(!l->incoming)
                queue_command(c, HCI_CREATE_CONNECTION_CANCEL, l->address, 6, 0);
        }
        else if(l->state == LINK_CONNECTING)
            failed(l, HCI_ERROR_CONNECTION_TIMEOUT);
    }

    if(!some && timer >= 0)
    {
        dos64k_timer_remove(timer);
        timer = -1;
    }
}

static void start_timer(void)
{
    if(timer >= 0) return;

    timer = dos64k_timer_add(TICK_MS, tick, NULL);

    if(timer < 0)
    {
        klog("bluetooth", "no timer for the connections (error %d)", -timer);
        timer = -1;
    }
}

// ----- The profiles' interface

int bt_connect(int index, const uint8_t address[6], uint8_t address_type, const bt_link_ops *ops, void *context,
               uint32_t *link_id)
{
    controller *c  = index >= 0 ? bt_controller_at((uint64_t)index) : NULL;
    bool        le = address_type != BT_ADDRESS_BREDR;

    if(!c) return -DOS64_E_INVALID_PARAMETER;
    if(c->state != DOS64_BLUETOOTH_ON || !c->acl_packets || (le ? !c->le : !c->bredr)) return -DOS64_E_NOT_READY;
    if(c->connecting) return -DOS64_E_WOULD_BLOCK;
    if(by_address((int)(c - bt_controllers), address, le)) return -DOS64_E_ALREADY_ASSIGNED;

    link *l = allocate(c, address, address_type, ops, context);

    if(!l) return -DOS64_E_NO_MEMORY;

    uint8_t  parameters[32];
    size_t   size;
    uint16_t opcode;

    if(le)
    {
        hci_le_parameters p = hci_le_default_parameters();

        // The legacy command, which DOS64's legacy scans allow; the extended one only on a controller without it,
        // as the two families may not be mixed until a reset.
        if(HCI_COMMANDS_LE_EXTENDED_CREATE_CONNECTION(c->commands) && !HCI_COMMANDS_LE_CREATE_CONNECTION(c->commands))
        {
            opcode = HCI_LE_EXTENDED_CREATE_CONNECTION;
            size   = hci_le_extended_create_connection(parameters, address, address_type, &p);
        }
        else
        {
            opcode = HCI_LE_CREATE_CONNECTION;
            size   = hci_le_create_connection(parameters, address, address_type, &p);
        }

        l->deadline = timer_ticks() + LE_CONNECT_TIMEOUT;
    }
    else
    {
        // What an inquiry told of the device, which pages it faster.
        uint8_t  mode   = 2;
        uint16_t offset = 0;
        uint64_t flags  = cpu_save_flags_and_disable();
        int      known  = bt_table_find(&c->table, address, false);

        if(known >= 0 && c->table.devices[known].page_known)
        {
            mode   = c->table.devices[known].page_scan_repetition_mode;
            offset = (uint16_t)(c->table.devices[known].clock_offset | 0x8000);
        }

        cpu_restore_flags(flags);
        opcode      = HCI_CREATE_CONNECTION;
        size        = hci_create_connection(parameters, address, mode, offset, HCI_FEATURE_ROLE_SWITCH(c->features));
        l->deadline = timer_ticks() + BREDR_CONNECT_TIMEOUT;
    }

    if(!queue_command(c, opcode, parameters, (uint8_t)size, l->id))
    {
        l->state = LINK_FREE;
        return -DOS64_E_WOULD_BLOCK;
    }

    char text[18];

    address_text(address, text);
    klog("bluetooth", "%s: link %u: connecting to %s (%s)", c->name, l->id, text,
         !le                                    ? "BR/EDR"
         : address_type == BT_ADDRESS_LE_RANDOM ? "LE, random"
                                                : "LE");
    c->connecting = l->id;
    *link_id      = l->id;
    return 0;
}

int bt_disconnect(uint32_t link_id, uint8_t reason)
{
    link       *l = by_id(link_id);
    controller *c = l ? controller_of(l) : NULL;

    if(!l || l->state == LINK_GONE) return -DOS64_E_NOT_CONNECTED;

    if(!c)
    {
        drop(l, HCI_ERROR_CONNECTION_TIMEOUT);
        return 0;
    }

    if(l->state == LINK_CONNECTING)
    {
        // Cancelled by the next tick, and given up once the controller has ended it.
        if(!l->cancelled) l->deadline = 1;

        return 0;
    }

    if(l->state != LINK_CONNECTED) return 0;

    uint8_t parameters[3];

    hci_disconnect(parameters, l->handle, reason);

    if(!queue_command(c, HCI_DISCONNECT, parameters, sizeof(parameters), l->id)) return -DOS64_E_WOULD_BLOCK;

    l->state    = LINK_DISCONNECTING;
    l->deadline = timer_ticks() + DISCONNECT_TIMEOUT;
    return 0;
}

int bt_links(int index, uint32_t *ids, int max)
{
    int n = 0;

    for(int i = 0; i < LINKS && n < max; i++)
        if(links[i].state == LINK_CONNECTED && controller_of(&links[i]) &&
           bt_controller_index(&bt_controllers[links[i].slot]) == index)
            ids[n++] = links[i].id;

    return n;
}

uint32_t bt_link_by_handle(const controller *c, uint16_t handle)
{
    link *l = by_handle((int)(c - bt_controllers), handle);

    return l && l->state == LINK_CONNECTED ? l->id : 0;
}

uint32_t bt_link_by_address(const controller *c, const uint8_t address[6], bool le)
{
    link *l = by_address((int)(c - bt_controllers), address, le);

    return l ? l->id : 0;
}

bool bt_link_info_get(uint32_t link_id, bt_link_info *info)
{
    link *l = by_id(link_id);

    if(!l || l->state != LINK_CONNECTED) return false;

    *info = (bt_link_info){.controller   = bt_controller_index(&bt_controllers[l->slot]),
                           .le           = l->le,
                           .central      = l->central,
                           .incoming     = l->incoming,
                           .address_type = l->address_type,
                           .handle       = l->handle,
                           .interval     = l->parameters.interval_max,
                           .latency      = l->parameters.latency,
                           .timeout      = l->parameters.timeout,
                           .features     = l->l2cap ? l->l2cap->features : 0};
    base_memcpy(info->address, l->address, 6);
    return true;
}

int bt_link_echo(uint32_t link_id, const uint8_t *data, size_t length)
{
    link       *l = by_id(link_id);
    controller *c = l ? controller_of(l) : NULL;

    if(!c || l->state != LINK_CONNECTED || !l->l2cap || l->le) return -DOS64_E_NOT_CONNECTED;
    if(!tx_room(c)) return -DOS64_E_WOULD_BLOCK;

    l->l2cap->now = timer_ticks();
    l2cap_echo(l->l2cap, data, length);
    return 0;
}

void bt_link_listen(const bt_link_ops *ops, void *context)
{
    incoming_ops     = ops;
    incoming_context = context;
}

int bt_l2cap_open(uint32_t link_id, uint16_t psm, const bt_channel_ops *ops, void *context, uint16_t *cid)
{
    link       *l = by_id(link_id);
    controller *c = l ? controller_of(l) : NULL;

    if(!c || l->state != LINK_CONNECTED || !l->l2cap) return -DOS64_E_NOT_CONNECTED;
    if(!tx_room(c)) return -DOS64_E_WOULD_BLOCK;

    l->l2cap->now = timer_ticks();

    l2cap_channel *channel = l2cap_connect(l->l2cap, psm, ops, context);

    if(!channel) return -DOS64_E_NO_MEMORY;

    *cid = channel->local_cid;
    return 0;
}

int bt_l2cap_listen(uint16_t psm, bool le, const bt_channel_ops *ops, void *context)
{
    for(int i = 0; i < LISTENERS; i++)
        if(!listeners[i].ops || (listeners[i].psm == psm && listeners[i].le == le))
        {
            listeners[i] = (listener){.psm = psm, .le = le, .ops = ops, .context = context};
            return 0;
        }

    return -DOS64_E_NO_MEMORY;
}

int bt_l2cap_fixed(uint16_t cid, const bt_channel_ops *ops, void *context)
{
    if(cid != L2CAP_CID_ATT && cid != L2CAP_CID_SMP) return -DOS64_E_INVALID_PARAMETER;

    fixed[cid] = (fixed_channel){.ops = ops, .context = context};
    return 0;
}

int bt_l2cap_send(uint32_t link_id, uint16_t cid, const void *data, size_t length)
{
    link       *l = by_id(link_id);
    controller *c = l ? controller_of(l) : NULL;

    if(!c || l->state != LINK_CONNECTED || !l->l2cap) return -DOS64_E_NOT_CONNECTED;

    l->l2cap->now = timer_ticks();

    if(cid < L2CAP_CID_DYNAMIC)
    {
        if(!l->le || (cid != L2CAP_CID_ATT && cid != L2CAP_CID_SMP)) return -DOS64_E_NOT_CONNECTED;
        if(length > L2CAP_MTU) return -DOS64_E_INVALID_DATA;
        if(!tx_room(c)) return -DOS64_E_WOULD_BLOCK;

        l2cap_send_fixed(l->l2cap, cid, data, length);
        return 0;
    }

    l2cap_channel *channel = l2cap_find(l->l2cap, cid);

    if(!channel) return -DOS64_E_NOT_CONNECTED;

    // Room for what goes now: the PDU, or on LE the K-frames the credits let go.
    uint32_t frames = 1;

    if(channel->le)
    {
        size_t mps = channel->remote_mps < L2CAP_LE_MPS ? channel->remote_mps : L2CAP_LE_MPS;

        frames = (uint32_t)((length + 2 + mps - 1) / mps);

        if(frames > channel->tx_credits) frames = channel->tx_credits;
    }

    if(tx_room(c) < frames) return -DOS64_E_WOULD_BLOCK;

    switch(l2cap_send(l->l2cap, channel, data, length))
    {
        case 0:
            return 0;
        case L2CAP_E_SIZE:
            return -DOS64_E_INVALID_DATA;
        case L2CAP_E_BUSY:
            return -DOS64_E_WOULD_BLOCK;
        default:
            return -DOS64_E_NOT_CONNECTED;
    }
}

int bt_l2cap_close(uint32_t link_id, uint16_t cid)
{
    link       *l = by_id(link_id);
    controller *c = l ? controller_of(l) : NULL;

    if(!c || l->state != LINK_CONNECTED || !l->l2cap) return -DOS64_E_NOT_CONNECTED;

    l2cap_channel *channel = l2cap_find(l->l2cap, cid);

    if(!channel) return -DOS64_E_NOT_CONNECTED;

    l->l2cap->now = timer_ticks();
    l2cap_disconnect(l->l2cap, channel);
    return 0;
}

bool bt_l2cap_channel_info(uint32_t link_id, uint16_t cid, uint16_t *psm, uint16_t *mtu)
{
    link          *l       = by_id(link_id);
    l2cap_channel *channel = l && l->state == LINK_CONNECTED && l->l2cap ? l2cap_find(l->l2cap, cid) : NULL;

    if(!channel) return false;

    *psm = channel->psm;
    *mtu = channel->remote_mtu < L2CAP_MTU ? channel->remote_mtu : L2CAP_MTU;
    return true;
}