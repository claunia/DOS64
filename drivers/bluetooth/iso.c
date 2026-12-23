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
 * @file iso.c
 * @brief LE's isochronous channels in the kernel's Bluetooth layer (D386): the controller's ISO buffers and features,
 * the CISes clients set up, their events, and their ISO data both ways.
 *
 * Written from the Bluetooth Core Specification 5.4, volume 4, part E (7.8.97 to 7.8.110, the CIG's and CIS's commands
 * and the ISO data path's; 7.7.65.25, LE CIS Established) and part B (ISO data over USB, on the bulk endpoints).
 */

#include <base/string.h>
#include <dos64/syscalls.h>

#include "arch/cpu.h"
#include "core/log.h"
#include "core/work.h"
#include "hci.h"
#include "iso.h"
#include "isodata.h"
#include "mm/kheap.h"

#define RX_SLOTS   8
#define TX_SLOTS   8
#define PACKET_MAX HCI_ACL_MAX  ///< An ISO data packet the interrupt keeps at most.
#define TX_SDU_MAX 512          ///< An SDU sent at most: two channels of LC3 at 48 kHz take 310.
#define CISES      (2 * ISO_CIS_MAX)

/// The commands of isochronous channels a client may send: LE's OCFs.
#define OCF_READ_ISO_TX_SYNC        0x0061
#define OCF_SET_CIG_PARAMETERS      0x0062
#define OCF_SET_CIG_PARAMETERS_TEST 0x0063
#define OCF_CREATE_CIS              0x0064
#define OCF_REMOVE_CIG              0x0065
#define OCF_SETUP_ISO_DATA_PATH     0x006E
#define OCF_REMOVE_ISO_DATA_PATH    0x006F
#define OCF_ISO_TRANSMIT_TEST       0x0070
#define OCF_ISO_READ_TEST_COUNTERS  0x0072
#define OCF_ISO_TEST_END            0x0073
#define OCF_READ_ISO_LINK_QUALITY   0x0075

#define HCI_LE_READ_LOCAL_FEATURES HCI_OPCODE(0x08, 0x0003)
#define HCI_LE_READ_BUFFER_SIZE_V2 HCI_OPCODE(0x08, 0x0060)
#define HCI_LE_SET_HOST_FEATURE    HCI_OPCODE(0x08, 0x0074)

/// LE Meta subevents of isochronous channels.
#define LE_EV_CIS_ESTABLISHED    0x19
#define LE_EV_CIS_REQUEST        0x1A
#define LE_EV_CREATE_BIG         0x1B
#define LE_EV_TERMINATE_BIG      0x1C
#define LE_EV_BIG_SYNC           0x1D
#define LE_EV_BIG_SYNC_LOST      0x1E
#define LE_EV_CIS_ESTABLISHED_V2 0x2A

typedef struct
{
    bool            used;
    uint16_t        handle;
    uint8_t         cig;
    int             owner;        ///< The client that set its CIG up, -1 when gone.
    uint16_t        outstanding;  ///< Packets the controller holds.
    iso_reassembly *reassembly;   ///< For an SDU in several packets, made when one comes.
} cis;

typedef struct
{
    uint16_t length;
    uint8_t  data[PACKET_MAX];
} rx_slot;

typedef struct
{
    uint16_t handle, sequence, length, sent;
    uint8_t  sdu[TX_SDU_MAX];
} tx_slot;

typedef struct
{
    volatile uint16_t free;  ///< ISO buffers holding no packet sent.
    cis               cises[CISES];
    volatile uint32_t rx_head, rx_tail;
    volatile bool     rx_queued;
    uint32_t          rx_dropped, tx_dropped;
    uint32_t          tx_head, tx_tail;
    rx_slot           rx[RX_SLOTS];
    tx_slot           tx[TX_SLOTS];
} iso_state;

static bt_iso_controller infos[CONTROLLERS];
static iso_state        *states[CONTROLLERS];  ///< Made for controllers with CISes, kept for the slot's next ones.

static int slot_of(const controller *c) { return (int)(c - bt_controllers); }

static bool feature(const uint8_t features[8], int bit) { return features[bit / 8] & (1u << (bit % 8)); }

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

/** The CIS of a handle; NULL when it is none. Called with interrupts off or from deferred work. */
static cis *cis_of(iso_state *s, uint16_t handle)
{
    for(int i = 0; s && i < CISES; i++)
        if(s->cises[i].used && s->cises[i].handle == handle) return &s->cises[i];

    return NULL;
}

// ----- The controller

void bt_iso_start(controller *c)
{
    int                slot = slot_of(c);
    bt_iso_controller *info = &infos[slot];
    uint8_t            r[BT_ANSWER_MAX];

    base_memset(info, 0, sizeof(*info));

    if(!c->le || bt_command(c, HCI_LE_READ_LOCAL_FEATURES, NULL, 0, r, 8, COMMAND_TIMEOUT) != 0) return;

    base_memcpy(info->features, r, 8);

    if(!feature(info->features, BT_LE_FEATURE_CIS_CENTRAL) && !feature(info->features, BT_LE_FEATURE_CIS_PERIPHERAL))
        return;

    if(!states[slot] && !(states[slot] = kzalloc(sizeof(iso_state))))
    {
        klog("bluetooth", "%s: no memory for isochronous channels", c->name);
        return;
    }

    bt_iso_reset(c);

    uint16_t le_mtu;
    uint8_t  le_packets, iso_packets;

    base_memset(r, 0, sizeof(r));

    if(bt_command(c, HCI_LE_READ_BUFFER_SIZE_V2, NULL, 0, r, 6, COMMAND_TIMEOUT) == 0 &&
       iso_buffer_size(r, 6, &le_mtu, &le_packets, &info->iso_mtu, &iso_packets))
        info->iso_packets = iso_packets;

    if(info->iso_mtu > PACKET_MAX - ISO_HEADER) info->iso_mtu = PACKET_MAX - ISO_HEADER;

    states[slot]->free = info->iso_packets;

    // The LE events the layer asks for, with LE CIS Established; then the host's support of isochronous channels,
    // which the controller needs before it sets a CIG up.
    const uint8_t mask[8]    = {0x3F, 0x02, 0x00, 0x01, 0, 0, 0, 0};
    const uint8_t support[2] = {BT_LE_FEATURE_ISO_HOST, 1};

    bt_command_ok(c, "asking for the isochronous channels' events", HCI_LE_SET_EVENT_MASK, mask, 8, NULL, 0);
    info->iso_host = bt_command_ok(c, "taking isochronous channels", HCI_LE_SET_HOST_FEATURE, support, 2, NULL, 0);

    klog("bluetooth", "%s: isochronous channels: CIS %s%s%s, %u ISO buffers of %u bytes%s", c->name,
         feature(info->features, BT_LE_FEATURE_CIS_CENTRAL) ? "central" : "",
         feature(info->features, BT_LE_FEATURE_CIS_CENTRAL) && feature(info->features, BT_LE_FEATURE_CIS_PERIPHERAL)
             ? " and "
             : "",
         feature(info->features, BT_LE_FEATURE_CIS_PERIPHERAL) ? "peripheral" : "", info->iso_packets, info->iso_mtu,
         info->iso_host ? "" : ", not taken");
}

void bt_iso_reset(controller *c)
{
    iso_state *s = states[slot_of(c)];

    if(!s) return;

    uint64_t flags = cpu_save_flags_and_disable();

    for(int i = 0; i < CISES; i++)
    {
        kfree(s->cises[i].reassembly);
        s->cises[i] = (cis){0};
    }

    s->rx_head = s->rx_tail = 0;
    s->tx_head = s->tx_tail = 0;
    s->free                 = infos[slot_of(c)].iso_packets;
    cpu_restore_flags(flags);
}

void bt_iso_info(const controller *c, bt_iso_controller *out) { *out = infos[slot_of(c)]; }

void bt_iso_forget_owner(int owner)
{
    for(int slot = 0; slot < CONTROLLERS; slot++)
        for(int i = 0; states[slot] && i < CISES; i++)
            if(states[slot]->cises[i].owner == owner) states[slot]->cises[i].owner = -1;
}

// ----- Receiving

static void rx_work(void *argument)
{
    controller *c = argument;
    iso_state  *s = states[slot_of(c)];

    if(!s) return;

    s->rx_queued = false;

    if(!c->used || c->gone) return;

    int index = bt_controller_index(c);

    // Taken in place: the interrupt fills a slot only once the head has moved past it.
    while(s->rx_head != s->rx_tail)
    {
        rx_slot   *r = &s->rx[s->rx_head % RX_SLOTS];
        iso_packet p;
        cis       *x = NULL;

        if(iso_parse(r->data, r->length, &p)) x = cis_of(s, p.handle);

        if(x && p.boundary == ISO_PB_COMPLETE)
            bt_export_iso_data(x->owner, index, p.handle, p.sequence, p.status, p.data,
                               p.status == ISO_STATUS_LOST ? 0 : p.length);
        else if(x && (x->reassembly || (x->reassembly = kzalloc(sizeof(iso_reassembly)))) &&
                iso_reassemble(x->reassembly, &p))
            bt_export_iso_data(x->owner, index, p.handle, x->reassembly->sequence, x->reassembly->status,
                               x->reassembly->sdu, x->reassembly->length);

        s->rx_head++;
    }
}

bool bt_iso_receive(controller *c, const uint8_t *packet, size_t length)
{
    iso_state *s = states[slot_of(c)];
    uint16_t   handle;

    if(!s || !iso_packet_handle(packet, length, &handle) || !cis_of(s, handle)) return false;

    if(length > PACKET_MAX || s->rx_tail - s->rx_head >= RX_SLOTS)
    {
        s->rx_dropped++;
        return true;
    }

    rx_slot *r = &s->rx[s->rx_tail % RX_SLOTS];

    r->length = (uint16_t)length;
    base_memcpy(r->data, packet, length);
    s->rx_tail++;

    if(!s->rx_queued)
    {
        s->rx_queued = true;

        if(!work_defer(rx_work, c)) s->rx_queued = false;
    }

    return true;
}

bool bt_iso_completed(controller *c, uint16_t handle, uint16_t count)
{
    iso_state *s = states[slot_of(c)];
    cis       *x = cis_of(s, handle);

    if(!x) return false;

    uint16_t done = count < x->outstanding ? count : x->outstanding;
    uint16_t most = infos[slot_of(c)].iso_packets;

    x->outstanding = (uint16_t)(x->outstanding - done);
    s->free        = (uint16_t)(s->free + done > most ? most : s->free + done);
    return true;
}

bool bt_iso_wants(const uint8_t *event, size_t length)
{
    if(length < 3 || event[0] != HCI_EV_LE_META) return false;

    switch(event[2])
    {
        case LE_EV_CIS_ESTABLISHED:
        case LE_EV_CIS_REQUEST:
        case LE_EV_CREATE_BIG:
        case LE_EV_TERMINATE_BIG:
        case LE_EV_BIG_SYNC:
        case LE_EV_BIG_SYNC_LOST:
        case LE_EV_CIS_ESTABLISHED_V2:
            return true;
        default:
            return false;
    }
}

void bt_iso_event(controller *c, const uint8_t *event, size_t length)
{
    iso_state *s     = states[slot_of(c)];
    int        owner = -1;

    // A CIS's events go to its client; the rest to every client.
    if((event[2] == LE_EV_CIS_ESTABLISHED || event[2] == LE_EV_CIS_ESTABLISHED_V2) && length >= 6)
    {
        cis *x = cis_of(s, le16(event + 4) & 0x0FFF);

        if(x) owner = x->owner;

        klog("bluetooth", "%s: CIS %03x %s (error %02x)", c->name, le16(event + 4) & 0x0FFF,
             event[3] ? "not established" : "established", event[3]);
    }
    else if(event[2] == LE_EV_CIS_REQUEST && length >= 7)
    {
        // DOS64 is never a CIS's peripheral: refused, unless a client takes it.
        cis *x = cis_of(s, le16(event + 5) & 0x0FFF);

        if(x) owner = x->owner;
    }

    bt_export_iso_event(owner, bt_controller_index(c), event, length);
}

bool bt_iso_disconnected(controller *c, const uint8_t *event, size_t length, uint16_t handle)
{
    iso_state *s = states[slot_of(c)];
    cis       *x = cis_of(s, handle);

    if(!x) return false;

    // Its buffers back; it stays a handle of its CIG, to be created again, until the CIG is removed.
    uint64_t flags = cpu_save_flags_and_disable();
    uint16_t most  = infos[slot_of(c)].iso_packets;

    s->free        = (uint16_t)(s->free + x->outstanding > most ? most : s->free + x->outstanding);
    x->outstanding = 0;
    cpu_restore_flags(flags);

    if(x->reassembly) x->reassembly->active = false;

    klog("bluetooth", "%s: CIS %03x disconnected (reason %02x)", c->name, handle, length >= 6 ? event[5] : 0);
    bt_export_iso_event(x->owner, bt_controller_index(c), event, length);
    return true;
}

// ----- Sending

bool bt_iso_pending(controller *c)
{
    iso_state *s = states[slot_of(c)];

    return s && s->tx_head != s->tx_tail && s->free;
}

void bt_iso_pump(controller *c)
{
    iso_state *s   = states[slot_of(c)];
    size_t     mtu = infos[slot_of(c)].iso_mtu;
    uint32_t   gen = c->generation;

    while(s && s->tx_head != s->tx_tail && c->generation == gen)
    {
        tx_slot *t = &s->tx[s->tx_head % TX_SLOTS];
        cis     *x = cis_of(s, t->handle);

        if(!x)
        {
            s->tx_head++;
            continue;
        }

        uint64_t flags = cpu_save_flags_and_disable();

        if(!s->free)
        {
            cpu_restore_flags(flags);
            break;
        }

        s->free--;
        x->outstanding++;
        cpu_restore_flags(flags);

        uint8_t  packet[ISO_HEADER + PACKET_MAX];
        size_t   size;
        size_t   take = iso_fragment(packet, &size, t->handle, t->sequence, t->sdu, t->length, t->sent, mtu);
        uint32_t at   = s->tx_head;

        t->sent = (uint16_t)(t->sent + take);

        if(!size || c->transport.send(c->transport.context, HCI_ACL_PACKET, packet, size) < 0)
        {
            if(c->generation != gen) break;

            flags = cpu_save_flags_and_disable();
            s->free++;

            if(x->outstanding) x->outstanding--;

            cpu_restore_flags(flags);
            t->sent = t->length;
            s->tx_dropped++;
        }

        if(t->sent >= t->length && s->tx_head == at) s->tx_head++;
    }
}

int bt_iso_send(controller *c, uint16_t handle, uint16_t sequence, const uint8_t *sdu, size_t length)
{
    iso_state *s = states[slot_of(c)];

    if(!cis_of(s, handle)) return -DOS64_E_NOT_CONNECTED;

    if(length > TX_SDU_MAX || !infos[slot_of(c)].iso_mtu) return -DOS64_E_INVALID_DATA;

    if(s->tx_tail - s->tx_head >= TX_SLOTS) return -DOS64_E_WOULD_BLOCK;

    tx_slot *t = &s->tx[s->tx_tail % TX_SLOTS];

    t->handle   = handle;
    t->sequence = sequence;
    t->length   = (uint16_t)length;
    t->sent     = 0;
    base_memcpy(t->sdu, sdu, length);
    s->tx_tail++;
    bt_tx_kick(c);
    return 0;
}

// ----- Commands

static void command_done(controller *c, uint16_t opcode, const uint8_t *parameters, uint8_t length, int status,
                         const uint8_t *reply, size_t reply_length, uint64_t cookie)
{
    iso_state *s     = states[slot_of(c)];
    int        owner = (int)(int32_t)(cookie >> 32);
    uint8_t    cig;
    uint16_t   handles[ISO_CIS_MAX];

    if(status == 0 && s &&
       (opcode == HCI_OPCODE(0x08, OCF_SET_CIG_PARAMETERS) || opcode == HCI_OPCODE(0x08, OCF_SET_CIG_PARAMETERS_TEST)))
    {
        int n = iso_cig_handles(reply, reply_length, &cig, handles, ISO_CIS_MAX);

        // The CIG's handles, new or the same again: ISO data of them is theirs from now on.
        for(int i = 0; i < n; i++)
        {
            cis *x = cis_of(s, handles[i]);

            for(int j = 0; j < CISES && !x; j++)
                if(!s->cises[j].used) x = &s->cises[j];

            if(!x) break;

            uint64_t flags = cpu_save_flags_and_disable();

            x->handle = handles[i];
            x->cig    = cig;
            x->owner  = owner;
            x->used   = true;
            cpu_restore_flags(flags);
        }

        klog("bluetooth", "%s: CIG %02x set up, %d CIS", c->name, cig, n);
    }
    else if(status == 0 && s && opcode == HCI_OPCODE(0x08, OCF_REMOVE_CIG) && length >= 1)
    {
        for(int i = 0; i < CISES; i++)
            if(s->cises[i].used && s->cises[i].cig == parameters[0])
            {
                uint64_t flags = cpu_save_flags_and_disable();

                kfree(s->cises[i].reassembly);
                s->cises[i] = (cis){0};
                cpu_restore_flags(flags);
            }

        klog("bluetooth", "%s: CIG %02x removed", c->name, parameters[0]);
    }

    bt_export_iso_command(owner, (uint32_t)cookie, status, reply, reply_length);
}

int bt_iso_command(controller *c, int owner, uint16_t opcode, const uint8_t *parameters, uint8_t length, uint32_t tag)
{
    bool allowed = false;

    if(opcode >> 10 == 0x08) switch(opcode & 0x03FF)
        {
            case OCF_READ_ISO_TX_SYNC:
            case OCF_SET_CIG_PARAMETERS:
            case OCF_SET_CIG_PARAMETERS_TEST:
            case OCF_CREATE_CIS:
            case OCF_REMOVE_CIG:
            case OCF_SETUP_ISO_DATA_PATH:
            case OCF_REMOVE_ISO_DATA_PATH:
            case OCF_ISO_TRANSMIT_TEST:
            case OCF_ISO_READ_TEST_COUNTERS:
            case OCF_ISO_TEST_END:
            case OCF_READ_ISO_LINK_QUALITY:
                allowed = true;
                break;
            default:
                break;
        }

    // A CIS is ended with Disconnect, as an ACL connection is: only a CIS's handle, here.
    if(opcode == HCI_DISCONNECT && length >= 3) allowed = cis_of(states[slot_of(c)], le16(parameters) & 0x0FFF);

    if(!allowed || !infos[slot_of(c)].iso_host) return -DOS64_E_INVALID_PARAMETER;

    return bt_queue_command_done(c, opcode, parameters, length, command_done, (uint64_t)(uint32_t)owner << 32 | tag)
               ? 0
               : -DOS64_E_WOULD_BLOCK;
}