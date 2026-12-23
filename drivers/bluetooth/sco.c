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
 * @file sco.c
 * @brief The Bluetooth layer's synchronous links, SCO and eSCO (D383): set up on a BR/EDR connection or taken from the
 * device, their settings tried best first, and their data carried by the transport's isochronous stream.
 *
 * Written from the Bluetooth Core Specification 5.4 (volume 4, part E, 7.1.26 to 7.1.28, 7.7.35 and 7.7.36; volume 4,
 * part B, 2.1, for USB's alternate settings) and the Hands-Free Profile 1.8's table of synchronous settings (5.7.1),
 * which the Headset profile's links use too. The commands go through connection.c's queue, as nothing here waits; the
 * events come from its deferred work. The data never goes through deferred work: the transport's isochronous stream
 * asks bt_sco_transmit() for the bytes of each packet it sends and hands the SCO packets it puts together to
 * bt_receive(), both in its interrupt, and the owner's fill and received callbacks run there. Synchronous flow control
 * stays off, as after a reset: the stream's pace is the link's. One link a controller at a time, as the USB transport's
 * alternate settings for one link are the ones used.
 */

#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>

#include "arch/cpu.h"
#include "bluetooth.h"
#include "controller.h"
#include "core/log.h"
#include "sco.h"

#define LINKS   4
#define ACCEPTS 4

typedef enum
{
    SCO_FREE,
    SCO_CONNECTING,  ///< Its Setup Synchronous Connection queued or sent.
    SCO_ACCEPTING,   ///< The device called; Accept queued.
    SCO_CONNECTED,
    SCO_DISCONNECTING,
} sco_state;

typedef struct
{
    volatile sco_state state;
    uint32_t           id;
    int                slot;
    uint32_t           generation;
    uint32_t           acl;
    uint8_t            address[6];
    uint16_t           handle;
    bool               transparent;
    bool               esco;
    uint8_t            air_mode;
    int                attempt;  ///< Which of the settings is being tried.
    const bt_sco_ops  *ops;
    void              *context;
} sco_link;

typedef struct
{
    uint32_t          acl;  ///< 0 for a free entry.
    bool              transparent;
    const bt_sco_ops *ops;
    void             *context;
} accept_entry;

/** What the transport's stream is sending of each controller: the SCO packet being cut into its packets. */
typedef struct
{
    uint16_t payload;  ///< The data of each SCO packet: three of the stream's packets, less the header.
    uint16_t length, at;
    uint8_t  packet[HCI_SCO_HEADER + HCI_SCO_MAX];
} stream_out;

static sco_link     links[LINKS];
static accept_entry accepts[ACCEPTS];
static stream_out   out[CONTROLLERS];
static uint32_t     next_id = 1;

/// The Hands-Free profile's settings (HFP 1.8, table 5.8), best first: eSCO's S3, S2 and S1, then SCO's D1 and D0 for
/// CVSD; T2 and T1 for transparent data. 2-EV3 alone is HCI_SCO_NO_EDR without its NO_2EV3 bit.
#define ONLY_2EV3 (HCI_SCO_NO_EDR & ~HCI_SCO_NO_2EV3)

static const hci_sco_settings cvsd[] = {
    {                   ONLY_2EV3, 0x000A, 0x01, HCI_VOICE_CVSD},
    {                   ONLY_2EV3, 0x0007, 0x01, HCI_VOICE_CVSD},
    {HCI_SCO_NO_EDR | HCI_SCO_EV3, 0x0007, 0x01, HCI_VOICE_CVSD},
    {HCI_SCO_NO_EDR | HCI_SCO_HV3, 0xFFFF, 0xFF, HCI_VOICE_CVSD},
    {HCI_SCO_NO_EDR | HCI_SCO_HV1, 0xFFFF, 0xFF, HCI_VOICE_CVSD},
};

static const hci_sco_settings transparent[] = {
    {                   ONLY_2EV3, 0x000D, 0x02, HCI_VOICE_TRANSPARENT},
    {HCI_SCO_NO_EDR | HCI_SCO_EV3, 0x0008, 0x02, HCI_VOICE_TRANSPARENT},
};

#define CVSD_COUNT        (int)(sizeof(cvsd) / sizeof(cvsd[0]))
#define TRANSPARENT_COUNT (int)(sizeof(transparent) / sizeof(transparent[0]))

static sco_link *by_id(uint32_t id)
{
    for(int i = 0; i < LINKS; i++)
        if(id && links[i].state != SCO_FREE && links[i].id == id) return &links[i];

    return NULL;
}

static sco_link *by_handle(int slot, uint16_t handle)
{
    for(int i = 0; i < LINKS; i++)
        if((links[i].state == SCO_CONNECTED || links[i].state == SCO_DISCONNECTING) && links[i].slot == slot &&
           links[i].handle == handle)
            return &links[i];

    return NULL;
}

static sco_link *by_address(int slot, const uint8_t address[6])
{
    for(int i = 0; i < LINKS; i++)
        if(links[i].state != SCO_FREE && links[i].slot == slot && !base_memcmp(links[i].address, address, 6))
            return &links[i];

    return NULL;
}

static controller *controller_of(const sco_link *l)
{
    controller *c = &bt_controllers[l->slot];

    return c->used && !c->gone && c->generation == l->generation ? c : NULL;
}

static bool slot_busy(int slot)
{
    for(int i = 0; i < LINKS; i++)
        if(links[i].state != SCO_FREE && links[i].slot == slot) return true;

    return false;
}

static sco_link *allocate(controller *c, uint32_t acl, const uint8_t address[6], bool transparent_data,
                          const bt_sco_ops *ops, void *context)
{
    for(int i = 0; i < LINKS; i++)
        if(links[i].state == SCO_FREE)
        {
            sco_link *l = &links[i];

            *l = (sco_link){.id          = BT_SCO_ID | next_id++,
                            .slot        = (int)(c - bt_controllers),
                            .generation  = c->generation,
                            .acl         = acl,
                            .transparent = transparent_data,
                            .ops         = ops,
                            .context     = context};
            base_memcpy(l->address, address, 6);

            if(next_id > 0x7FFFFFFF) next_id = 1;

            return l;
        }

    return NULL;
}

/** Whether the controller may try setting @p attempt: eSCO's need its features, 2-EV3 EDR's too. */
static bool may_try(const controller *c, bool transparent_data, int attempt)
{
    const hci_sco_settings *s = transparent_data ? &transparent[attempt] : &cvsd[attempt];
    bool esco = s->packet_types & (HCI_SCO_EV3 | HCI_SCO_EV4 | HCI_SCO_EV5) || s->packet_types == ONLY_2EV3;

    if(esco && !HCI_FEATURE_ESCO(c->features)) return false;
    if(s->packet_types == ONLY_2EV3 && !HCI_FEATURE_EDR_ESCO_2M(c->features)) return false;

    return true;
}

/** Queues the setup of the next settings the controller may try: false when none is left. */
static bool try_next(controller *c, sco_link *l)
{
    int count = l->transparent ? TRANSPARENT_COUNT : CVSD_COUNT;

    while(l->attempt < count && !may_try(c, l->transparent, l->attempt)) l->attempt++;

    if(l->attempt >= count) return false;

    bt_link_info info;
    uint8_t      parameters[17];

    if(!bt_link_info_get(l->acl, &info)) return false;

    hci_setup_synchronous(parameters, info.handle, l->transparent ? &transparent[l->attempt] : &cvsd[l->attempt]);
    l->state = SCO_CONNECTING;
    return bt_queue_command(c, HCI_SETUP_SYNCHRONOUS, parameters, sizeof(parameters), l->id);
}

/** A link that could not be made: its owner told, its entry freed. */
static void failed(sco_link *l, int status)
{
    const bt_sco_ops *ops     = l->ops;
    void             *context = l->context;
    uint32_t          id      = l->id;

    klog("bluetooth", "link %u: synchronous link failed (error %02x)", l->acl, status & 0xFF);
    l->state = SCO_FREE;

    if(ops && ops->connected) ops->connected(context, id, status ? status : -1);
}

/** A link gone: the transport's stream stopped when it was the controller's last, its owner told. */
static void gone(sco_link *l, uint8_t reason)
{
    controller       *c         = controller_of(l);
    bool              connected = l->state == SCO_CONNECTED || l->state == SCO_DISCONNECTING;
    const bt_sco_ops *ops       = l->ops;
    void             *context   = l->context;
    uint32_t          id        = l->id;

    if(!connected)
    {
        failed(l, reason);
        return;
    }

    uint64_t flags = cpu_save_flags_and_disable();

    l->state = SCO_FREE;
    cpu_restore_flags(flags);
    klog("bluetooth", "link %u: synchronous link %03x gone (reason %02x)", l->acl, l->handle, reason);

    if(c && c->transport.sco && !slot_busy(l->slot)) c->transport.sco(c->transport.context, 0, false);

    if(ops && ops->disconnected) ops->disconnected(context, id, reason);
}

/** A link made: the transport's stream started for it, its owner told. */
static void made(controller *c, sco_link *l, const hci_sync_connection *e)
{
    int     slot = (int)(c - bt_controllers);
    uint8_t parameters[3];
    int size = c->transport.sco ? c->transport.sco(c->transport.context, 1, e->air_mode == HCI_AIR_TRANSPARENT) : -1;

    l->handle   = e->handle;
    l->esco     = e->link_type == HCI_LINK_ESCO;
    l->air_mode = e->air_mode;

    if(size <= 0)
    {
        klog("bluetooth", "%s: the transport carries no synchronous data: link %03x ended", c->name, e->handle);
        hci_disconnect(parameters, e->handle, HCI_ERROR_LOCAL_HOST);
        bt_queue_command(c, HCI_DISCONNECT, parameters, sizeof(parameters), 0);
        failed(l, -1);
        return;
    }

    // Three of the stream's packets carry a SCO packet: its header and the rest, as the controller's buffers allow.
    unsigned payload = (unsigned)size * 3 - HCI_SCO_HEADER;

    if(c->sco_mtu && payload > c->sco_mtu) payload = c->sco_mtu;
    if(payload > HCI_SCO_MAX) payload = HCI_SCO_MAX;

    uint64_t flags = cpu_save_flags_and_disable();

    out[slot].payload = (uint16_t)payload;
    out[slot].length  = 0;
    out[slot].at      = 0;
    l->state          = SCO_CONNECTED;
    cpu_restore_flags(flags);

    klog("bluetooth", "link %u: %s link %03x up, %s, interval %u, %u bytes a packet each way, %u a SCO packet", l->acl,
         l->esco ? "eSCO" : "SCO", l->handle,
         l->air_mode == HCI_AIR_TRANSPARENT ? "transparent"
         : l->air_mode == HCI_AIR_CVSD      ? "CVSD"
                                            : "another coding",
         e->interval, e->tx_length, payload);

    if(l->ops && l->ops->connected) l->ops->connected(l->context, l->id, 0);
}

// ----- connection.c's hooks

bool bt_sco_wants(const uint8_t *event, size_t length)
{ return length >= 1 && (event[0] == HCI_EV_SYNC_CONNECTION_COMPLETE || event[0] == HCI_EV_SYNC_CONNECTION_CHANGED); }

void bt_sco_event(controller *c, const uint8_t *event, size_t length)
{
    hci_sync_connection e;
    int                 slot = (int)(c - bt_controllers);

    if(!hci_sync_connection_event(event, length, &e)) return;

    if(e.changed)
    {
        if(!e.status)
            klog("bluetooth", "%s: synchronous link %03x changed: interval %u, %u bytes a packet", c->name, e.handle,
                 e.interval, e.tx_length);

        return;
    }

    sco_link *l = by_address(slot, e.address);

    if(!l || (l->state != SCO_CONNECTING && l->state != SCO_ACCEPTING))
    {
        // Nobody asked for it: let go.
        if(!e.status)
        {
            uint8_t parameters[3];

            hci_disconnect(parameters, e.handle, HCI_ERROR_REMOTE_USER);
            bt_queue_command(c, HCI_DISCONNECT, parameters, sizeof(parameters), 0);
        }

        return;
    }

    if(!e.status)
    {
        made(c, l, &e);
        return;
    }

    // The next settings, unless the device called or none is left.
    if(l->state == SCO_CONNECTING)
    {
        klog("bluetooth", "link %u: synchronous settings %d refused (error %02x)", l->acl, l->attempt, e.status);
        l->attempt++;

        if(try_next(c, l)) return;
    }

    failed(l, e.status);
}

void bt_sco_command_failed(controller *c, uint16_t opcode, uint32_t id, int status)
{
    sco_link *l = by_id(id);

    if(!l) return;

    if(opcode == HCI_SETUP_SYNCHRONOUS && l->state == SCO_CONNECTING)
    {
        l->attempt++;

        if(status > 0 && try_next(c, l)) return;

        failed(l, status);
    }
    else if(opcode == HCI_ACCEPT_SYNCHRONOUS && l->state == SCO_ACCEPTING)
        failed(l, status);
    else if(opcode == HCI_DISCONNECT && status == HCI_ERROR_UNKNOWN_CONNECTION)
        gone(l, HCI_ERROR_LOCAL_HOST);
}

bool bt_sco_disconnected(controller *c, uint16_t handle, uint8_t reason)
{
    sco_link *l = by_handle((int)(c - bt_controllers), handle);

    if(!l) return false;

    gone(l, reason);
    return true;
}

bool bt_sco_request(controller *c, const uint8_t address[6], uint8_t link_type)
{
    if(link_type != HCI_LINK_SCO && link_type != HCI_LINK_ESCO) return false;

    int           slot = (int)(c - bt_controllers);
    uint32_t      acl  = bt_link_by_address(c, address, false);
    accept_entry *a    = NULL;
    uint8_t       parameters[21];

    for(int i = 0; i < ACCEPTS && acl; i++)
        if(accepts[i].acl == acl) a = &accepts[i];

    sco_link *l = a && !slot_busy(slot) && c->transport.sco
                      ? allocate(c, acl, address, a->transparent, a->ops, a->context)
                      : NULL;

    if(!l)
    {
        klog("bluetooth", "%s: a device's synchronous link refused", c->name);
        hci_address_reason(parameters, address, HCI_ERROR_LIMITED_RESOURCES);
        bt_queue_command(c, HCI_REJECT_SYNCHRONOUS, parameters, 7, 0);
        return true;
    }

    // Any packets the device asks for, at any latency.
    hci_sco_settings s = {.packet_types = link_type == HCI_LINK_SCO ? HCI_SCO_HV1 | HCI_SCO_HV2 | HCI_SCO_HV3 : 0x003F,
                          .max_latency  = 0xFFFF,
                          .retransmission = 0xFF,
                          .voice_setting  = a->transparent ? HCI_VOICE_TRANSPARENT : HCI_VOICE_CVSD};

    l->state = SCO_ACCEPTING;
    hci_accept_synchronous(parameters, address, &s);
    bt_queue_command(c, HCI_ACCEPT_SYNCHRONOUS, parameters, sizeof(parameters), l->id);
    return true;
}

void bt_sco_link_down(uint32_t acl)
{
    for(int i = 0; i < ACCEPTS; i++)
        if(accepts[i].acl == acl) accepts[i] = (accept_entry){0};

    for(int i = 0; i < LINKS; i++)
        if(links[i].state != SCO_FREE && links[i].acl == acl) gone(&links[i], HCI_ERROR_CONNECTION_TIMEOUT);
}

void bt_sco_reset(controller *c)
{
    int slot = (int)(c - bt_controllers);

    for(int i = 0; i < LINKS; i++)
        if(links[i].state != SCO_FREE && links[i].slot == slot) gone(&links[i], HCI_ERROR_LOCAL_HOST);
}

// ----- The data, in the transport's interrupt

void bt_sco_receive(controller *c, const uint8_t *packet, size_t length)
{
    uint16_t       handle;
    uint8_t        status;
    const uint8_t *data;
    size_t         n;
    sco_link      *l;

    if(!hci_sco_parse(packet, length, &handle, &status, &data, &n) || !n ||
       !(l = by_handle((int)(c - bt_controllers), handle)) || l->state != SCO_CONNECTED || !l->ops || !l->ops->received)
        return;

    // Nothing received in the air: silence, as long as it was.
    if(status == HCI_SCO_NO_DATA)
    {
        uint8_t zeros[HCI_SCO_MAX] = {0};

        l->ops->received(l->context, l->id, zeros, n);
        return;
    }

    l->ops->received(l->context, l->id, data, n);
}

size_t bt_sco_transmit(int slot, uint8_t *to, size_t room)
{
    if(slot < 0 || slot >= CONTROLLERS) return 0;

    sco_link *l = NULL;

    for(int i = 0; i < LINKS && !l; i++)
        if(links[i].state == SCO_CONNECTED && links[i].slot == slot) l = &links[i];

    stream_out *s = &out[slot];

    if(!l || !s->payload) return 0;

    size_t done = 0;

    while(done < room)
    {
        if(s->at >= s->length)
        {
            uint8_t *payload = s->packet + HCI_SCO_HEADER;

            hci_sco_header(s->packet, l->handle, (uint8_t)s->payload);
            base_memset(payload, 0, s->payload);

            if(l->ops && l->ops->fill) l->ops->fill(l->context, l->id, payload, s->payload);

            s->length = (uint16_t)(HCI_SCO_HEADER + s->payload);
            s->at     = 0;
        }

        size_t take = s->length - s->at < room - done ? (size_t)(s->length - s->at) : room - done;

        base_memcpy(to + done, s->packet + s->at, take);
        s->at = (uint16_t)(s->at + take);
        done += take;
    }

    return done;
}

// ----- The interface

int bt_sco_open(uint32_t acl, bool transparent_data, const bt_sco_ops *ops, void *context, uint32_t *sco)
{
    bt_link_info info;

    if(!ops || !sco) return -DOS64_E_INVALID_PARAMETER;
    if(!bt_link_info_get(acl, &info) || info.le) return -DOS64_E_NOT_CONNECTED;

    controller *c = bt_controller_at((uint64_t)info.controller);

    if(!c) return -DOS64_E_NOT_CONNECTED;
    if(!c->transport.sco) return -DOS64_E_NOT_SUPPORTED;
    if(slot_busy((int)(c - bt_controllers))) return -DOS64_E_ALREADY_ASSIGNED;

    sco_link *l = allocate(c, acl, info.address, transparent_data, ops, context);

    if(!l) return -DOS64_E_NO_MEMORY;

    if(!try_next(c, l))
    {
        l->state = SCO_FREE;
        return transparent_data && !HCI_FEATURE_ESCO(c->features) ? -DOS64_E_NOT_SUPPORTED : -DOS64_E_WOULD_BLOCK;
    }

    klog("bluetooth", "link %u: setting a synchronous link up (%s)", acl, transparent_data ? "transparent" : "CVSD");
    *sco = l->id;
    return 0;
}

int bt_sco_accept(uint32_t acl, bool transparent_data, const bt_sco_ops *ops, void *context)
{
    accept_entry *free_entry = NULL;

    for(int i = 0; i < ACCEPTS; i++)
    {
        if(accepts[i].acl == acl)
        {
            accepts[i] = ops ? (accept_entry){acl, transparent_data, ops, context} : (accept_entry){0};
            return 0;
        }

        if(!accepts[i].acl && !free_entry) free_entry = &accepts[i];
    }

    if(!ops) return 0;
    if(!bt_link_info_get(acl, &(bt_link_info){0})) return -DOS64_E_NOT_CONNECTED;
    if(!free_entry) return -DOS64_E_NO_MEMORY;

    *free_entry = (accept_entry){acl, transparent_data, ops, context};
    return 0;
}

int bt_sco_close(uint32_t sco)
{
    sco_link   *l = by_id(sco);
    controller *c = l ? controller_of(l) : NULL;

    if(!l) return -DOS64_E_NOT_CONNECTED;

    if(!c)
    {
        gone(l, HCI_ERROR_CONNECTION_TIMEOUT);
        return 0;
    }

    if(l->state == SCO_CONNECTED)
    {
        uint8_t parameters[3];

        // The stream sends nothing more of it; its Disconnection Complete frees it.
        uint64_t flags = cpu_save_flags_and_disable();

        l->state = SCO_DISCONNECTING;
        cpu_restore_flags(flags);
        hci_disconnect(parameters, l->handle, HCI_ERROR_REMOTE_USER);
        bt_queue_command(c, HCI_DISCONNECT, parameters, sizeof(parameters), l->id);
        return 0;
    }

    // Being set up: given up now; a link made after is let go as nobody's.
    if(l->state == SCO_CONNECTING || l->state == SCO_ACCEPTING) failed(l, HCI_ERROR_LOCAL_HOST);

    return 0;
}

bool bt_sco_info(uint32_t sco, uint32_t *acl, bool *esco, uint8_t *air_mode)
{
    sco_link *l = by_id(sco);

    if(!l || l->state != SCO_CONNECTED) return false;

    if(acl) *acl = l->acl;
    if(esco) *esco = l->esco;
    if(air_mode) *air_mode = l->air_mode;

    return true;
}