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
 * @file export.c
 * @brief The Bluetooth layer for loadable drivers (D378): the paired devices, connections and L2CAP channels of
 * bluetooth.h behind driver.h's dos64k_bluetooth_* functions.
 *
 * A thin layer: a driver registers a client, whose callbacks come from deferred work as bluetooth.h's do. Connections
 * are shared: a driver connecting to a device already connected (by a program, a pairing, the device itself or
 * another driver) holds that connection, and one this layer made is ended when its last holder lets it go. Every
 * client hears of every connection made and gone, whoever made it, from a timer that compares the connections with
 * those it saw last, and of the channels it opened or that devices opened to the PSMs it listens on. A send that
 * finds the controller's queue full is refused as busy, and the client is told when there is room again. Addresses
 * are written as programs see them, their most significant byte first. RFCOMM's DLCs, DOS64's SDP records and the
 * synchronous links (D383) are rfcommlink.c's, sdpserver.c's and sco.c's, each client's callbacks given its own
 * context.
 *
 * For LE Audio (D386), a client sends the commands of LE's isochronous channels through iso.c, which hands it its
 * CISes' events and ISO data, and uses ATT on the LE connections it holds once the HID host is done with it there.
 */

#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>

#include "arch/cpu.h"
#include "bluetooth.h"
#include "controller.h"
#include "core/log.h"
#include "core/work.h"
#include "hidhost.h"
#include "iso.h"
#include "l2cap.h"
#include "mm/kheap.h"
#include "security.h"

#define CLIENTS  4
#define KNOWN    16  ///< Connections followed, as connection.c has.
#define CHANNELS 32
#define TICK_MS  100
#define LISTENS  8

typedef struct
{
    uint32_t link;
    bool     made;     ///< This layer made it, and ends it when nobody holds it.
    bool     up;       ///< Connected, as the clients were told.
    uint8_t  holders;  ///< A bit a client.
    uint8_t  tell;     ///< Clients to tell it is connected (dos64k_bluetooth_connect() of a connection made).
} known_link;

typedef struct
{
    uint32_t link;
    uint16_t cid;
    int      client;
    bool     busy;  ///< A send was refused for the queue: told when there is room.
} channel;

typedef struct
{
    uint16_t psm;
    int      client;
} listen_entry;

static dos64_bluetooth_client *clients[CLIENTS];
static known_link              known[KNOWN];
static channel                 channels[CHANNELS];
static listen_entry            listens[LISTENS];
static int                     timer = -1;
static bool                    flush_queued;

static void tick(void *unused);

/** Whether a client's structure, of its own size, has the field @p f, which the structure grew by. */
#define HAS(client, f) ((client)->size >= offsetof(dos64_bluetooth_client, f) + sizeof((client)->f) && (client)->f)

static int client_index(const dos64_bluetooth_client *client)
{
    for(int i = 0; i < CLIENTS; i++)
        if(client && clients[i] == client) return i;

    return -1;
}

static known_link *known_of(uint32_t link)
{
    for(int i = 0; i < KNOWN; i++)
        if(link && known[i].link == link) return &known[i];

    return NULL;
}

static known_link *known_add(uint32_t link)
{
    known_link *k = known_of(link);

    for(int i = 0; i < KNOWN && !k; i++)
        if(!known[i].link)
        {
            k       = &known[i];
            *k      = (known_link){0};
            k->link = link;
        }

    return k;
}

static channel *channel_of(uint32_t link, uint16_t cid)
{
    for(int i = 0; i < CHANNELS; i++)
        if(channels[i].link == link && channels[i].cid == cid && channels[i].client >= 0) return &channels[i];

    return NULL;
}

static channel *channel_add(uint32_t link, uint16_t cid, int client)
{
    channel *ch = channel_of(link, cid);

    for(int i = 0; i < CHANNELS && !ch; i++)
        if(channels[i].client < 0 || !channels[i].link) ch = &channels[i];

    if(ch) *ch = (channel){.link = link, .cid = cid, .client = client};

    return ch;
}

/** HCI's order, least significant byte first, from a program's, and back. */
static void reversed(uint8_t out[6], const uint8_t in[6])
{
    for(int i = 0; i < 6; i++) out[i] = in[5 - i];
}

// ----- The clients' callbacks

static void tell_link(uint32_t link, bool up, uint8_t reason)
{
    for(int i = 0; i < CLIENTS; i++)
        if(clients[i] && clients[i]->link) clients[i]->link(clients[i]->context, link, up, reason);
}

/** A connection went: its clients told, its channels forgotten. */
static void link_gone(known_link *k, uint8_t reason)
{
    uint32_t link = k->link;
    bool     told = k->up || k->holders;

    *k = (known_link){0};

    for(int i = 0; i < CHANNELS; i++)
        if(channels[i].link == link) channels[i] = (channel){.client = -1};

    if(told) tell_link(link, false, reason);
}

static void link_connected(void *context, uint32_t link, int status)
{
    known_link *k = known_of(link);

    (void)context;

    if(!k) return;

    uint8_t holders = k->holders;

    for(int i = 0; i < CLIENTS; i++)
        if((holders & (1u << i)) && clients[i] && clients[i]->connected)
            clients[i]->connected(clients[i]->context, link, status);

    // Others hear of it from the timer, as of any connection.
    if(status) *k = (known_link){0};
}

static void link_disconnected(void *context, uint32_t link, uint8_t reason)
{
    known_link *k = known_of(link);

    (void)context;

    if(k) link_gone(k, reason);
}

static const bt_link_ops link_ops = {.connected = link_connected, .disconnected = link_disconnected};

static void channel_opened(void *context, uint32_t link, uint16_t cid)
{
    int      client = (int)(intptr_t)context;
    uint16_t psm = 0, mtu = 0;

    if(client < 0 || client >= CLIENTS || !clients[client] || !bt_l2cap_channel_info(link, cid, &psm, &mtu))
    {
        bt_l2cap_close(link, cid);
        return;
    }

    if(!channel_add(link, cid, client))
    {
        klog("bluetooth", "link %u: channel %04x closed: no room for it", link, cid);
        bt_l2cap_close(link, cid);
        return;
    }

    if(clients[client]->opened) clients[client]->opened(clients[client]->context, link, cid, psm, mtu);
}

static void channel_closed(void *context, uint32_t link, uint16_t cid, int reason)
{
    int      client = (int)(intptr_t)context;
    channel *ch     = channel_of(link, cid);

    if(ch) *ch = (channel){.client = -1};

    if(client >= 0 && client < CLIENTS && clients[client] && clients[client]->closed)
        clients[client]->closed(clients[client]->context, link, cid, reason);
}

static void channel_received(void *context, uint32_t link, uint16_t cid, const uint8_t *data, size_t length)
{
    int client = (int)(intptr_t)context;

    if(client >= 0 && client < CLIENTS && clients[client] && clients[client]->received)
        clients[client]->received(clients[client]->context, link, cid, data, length);
}

static void channel_sent(void *context, uint32_t link, uint16_t cid)
{
    int      client = (int)(intptr_t)context;
    channel *ch     = channel_of(link, cid);

    if(ch) ch->busy = false;

    if(client >= 0 && client < CLIENTS && clients[client] && clients[client]->sent)
        clients[client]->sent(clients[client]->context, link, cid);
}

static const bt_channel_ops channel_ops = {
    .opened = channel_opened, .closed = channel_closed, .received = channel_received, .sent = channel_sent};

// ----- The timer: connections made and gone, room to send

/** Tells the holders of connections already made that asked for them, from deferred work. */
static void flush(void *unused)
{
    (void)unused;
    flush_queued = false;

    for(int k = 0; k < KNOWN; k++)
    {
        uint8_t tell = known[k].tell;

        known[k].tell = 0;

        for(int i = 0; i < CLIENTS && known[k].link; i++)
            if((tell & (1u << i)) && clients[i] && clients[i]->connected)
                clients[i]->connected(clients[i]->context, known[k].link, 0);
    }
}

static void tick(void *unused)
{
    uint32_t ids[KNOWN];
    bool     seen[KNOWN] = {false};

    (void)unused;

    for(int index = 0; bt_controller_at((uint64_t)index); index++)
    {
        int n = bt_links(index, ids, KNOWN);

        for(int i = 0; i < n; i++)
        {
            known_link *k = known_add(ids[i]);

            if(!k) continue;

            seen[k - known] = true;

            if(!k->up)
            {
                k->up = true;
                tell_link(k->link, true, 0);
            }
        }
    }

    // Gone without this layer hearing it: the connections other owners made.
    for(int i = 0; i < KNOWN; i++)
        if(known[i].link && known[i].up && !seen[i] && !bt_link_info_get(known[i].link, &(bt_link_info){0}))
            link_gone(&known[i], HCI_ERROR_CONNECTION_TIMEOUT);

    // Room again in a controller's queue: the channels refused told.
    for(int i = 0; i < CHANNELS; i++)
    {
        channel     *ch = &channels[i];
        bt_link_info info;

        if(ch->client < 0 || !ch->busy || !bt_link_info_get(ch->link, &info)) continue;

        controller *c = bt_controller_at((uint64_t)info.controller);

        if(!c || c->tx_tail - c->tx_head >= BT_TX_SLOTS) continue;

        ch->busy = false;
        channel_sent((void *)(intptr_t)ch->client, ch->link, ch->cid);
    }
}

// ----- The functions

DOS64_KERNEL_API int dos64k_bluetooth_register(dos64_bluetooth_client *client)
{
    // A driver built before the structure grew is taken: what it lacks it is not told.
    if(!client || client->size < offsetof(dos64_bluetooth_client, command)) return -DOS64_E_INVALID_PARAMETER;

    if(client_index(client) >= 0) return 0;

    for(int i = 0; i < CLIENTS; i++)
        if(!clients[i])
        {
            if(timer < 0)
            {
                for(int c = 0; c < CHANNELS; c++)
                    if(!channels[c].link) channels[c].client = -1;

                timer = dos64k_timer_add(TICK_MS, tick, NULL);

                if(timer < 0) return timer;
            }

            clients[i] = client;
            return 0;
        }

    return -DOS64_E_NO_MEMORY;
}

DOS64_KERNEL_API void dos64k_bluetooth_unregister(dos64_bluetooth_client *client)
{
    int i = client_index(client);

    if(i < 0) return;

    // Its channels closed, its listening ended, its connections let go.
    for(int c = 0; c < CHANNELS; c++)
        if(channels[c].client == i)
        {
            bt_l2cap_close(channels[c].link, channels[c].cid);
            channels[c] = (channel){.client = -1};
        }

    for(int l = 0; l < LISTENS; l++)
        if(listens[l].psm && listens[l].client == i)
        {
            bt_l2cap_listen(listens[l].psm, false, NULL, NULL);
            listens[l] = (listen_entry){0};
        }

    for(int k = 0; k < KNOWN; k++)
        if(known[k].link && (known[k].holders & (1u << i))) dos64k_bluetooth_release(client, known[k].link);

    clients[i] = NULL;
    bt_iso_forget_owner(i);

    bool any = false;

    for(int c = 0; c < CLIENTS; c++) any |= clients[c] != NULL;

    if(!any && timer >= 0)
    {
        dos64k_timer_remove(timer);
        timer = -1;
    }
}

DOS64_KERNEL_API int dos64k_bluetooth_paired(dos64_bluetooth_paired *out, int max)
{
    bt_table               *heard  = kmalloc(sizeof(*heard));
    dos64_bluetooth_device *paired = kmalloc(sizeof(*paired) * DOS64_BLUETOOTH_PAIRED_MAX);
    int                     n      = 0;

    if(!heard || !paired)
    {
        kfree(heard);
        kfree(paired);
        return -DOS64_E_NO_MEMORY;
    }

    for(int index = 0; bt_controller_at((uint64_t)index); index++)
    {
        controller *c     = bt_controller_at((uint64_t)index);
        uint64_t    flags = cpu_save_flags_and_disable();

        base_memcpy(heard, &c->table, sizeof(*heard));
        cpu_restore_flags(flags);

        // Those heard, under their identity when they change their address; then those not heard.
        for(int i = 0; i < heard->count; i++)
        {
            const bt_device *d     = &heard->devices[i];
            uint16_t         extra = bt_security_flags(c, d);
            uint8_t          identity[6];
            bool             random;

            if(!(extra & DOS64_BLUETOOTH_DEVICE_PAIRED)) continue;

            if(n < max)
            {
                dos64_bluetooth_device *o = &out[n].device;

                *o = (dos64_bluetooth_device){.kind         = d->kind,
                                              .signal       = d->rssi,
                                              .flags        = (uint16_t)(d->flags | extra),
                                              .appearance   = d->appearance,
                                              .device_class = d->device_class};

                if(bt_security_identity(c, d, identity, &random))
                {
                    reversed(o->address, identity);
                    o->flags = (uint16_t)((o->flags & ~DOS64_BLUETOOTH_DEVICE_RANDOM) |
                                          (random ? DOS64_BLUETOOTH_DEVICE_RANDOM : 0));
                }
                else
                    reversed(o->address, d->address);

                base_strlcpy(o->name, d->name, sizeof(o->name));

                if(bt_security_battery(c, d->address, &o->battery)) o->flags |= DOS64_BLUETOOTH_DEVICE_BATTERY;

                out[n].controller = index;
            }

            n++;
        }

        int unheard = bt_security_unheard(c, heard, paired, DOS64_BLUETOOTH_PAIRED_MAX);

        for(int i = 0; i < unheard; i++, n++)
            if(n < max)
            {
                out[n].controller = index;
                out[n].device     = paired[i];
            }
    }

    kfree(heard);
    kfree(paired);
    return n;
}

DOS64_KERNEL_API int dos64k_bluetooth_connect(dos64_bluetooth_client *client, int controller_index,
                                              const dos64_bluetooth_address *address, uint32_t *link)
{
    int i = client_index(client);

    if(i < 0 || !address || !link) return -DOS64_E_INVALID_PARAMETER;

    controller *c = controller_index >= 0 ? bt_controller_at((uint64_t)controller_index) : NULL;

    if(!c) return -DOS64_E_NO_MORE_FILES;

    uint8_t to[6], type;
    bool le = address->type == DOS64_BLUETOOTH_ADDRESS_LE_PUBLIC || address->type == DOS64_BLUETOOTH_ADDRESS_LE_RANDOM;

    reversed(to, address->address);
    type = !le                                                  ? BT_ADDRESS_BREDR
           : address->type == DOS64_BLUETOOTH_ADDRESS_LE_RANDOM ? BT_ADDRESS_LE_RANDOM
                                                                : BT_ADDRESS_LE_PUBLIC;

    // Connected already, by anyone: held, and its connected told from deferred work. A paired LE device that changes
    // its address is connected from another than the one it was paired with.
    uint32_t existing = bt_link_by_address(c, to, le);
    uint32_t ids[KNOWN];
    int      count = le && !existing ? bt_links(controller_index, ids, KNOWN) : 0;

    for(int l = 0; l < count && !existing; l++)
    {
        bt_link_info info;
        bt_bond      bond;

        if(bt_link_info_get(ids[l], &info) && info.le && bt_security_bond(c, info.address, &bond) &&
           !base_memcmp(bond.address, to, 6))
            existing = ids[l];
    }

    if(existing)
    {
        bt_link_info info;
        known_link  *k = known_add(existing);

        if(!k) return -DOS64_E_NO_MEMORY;

        // Still being made by another: tried again later.
        if(!bt_link_info_get(existing, &info) && !(k->holders && k->made)) return -DOS64_E_WOULD_BLOCK;

        k->holders |= (uint8_t)(1u << i);

        if(bt_link_info_get(existing, &info))
        {
            k->tell |= (uint8_t)(1u << i);

            if(!flush_queued) flush_queued = work_defer(flush, NULL);
        }

        *link = existing;
        return 0;
    }

    int status = bt_connect(controller_index, to, type, &link_ops, NULL, link);

    if(status) return status;

    known_link *k = known_add(*link);

    if(!k)
    {
        bt_disconnect(*link, HCI_ERROR_REMOTE_USER);
        return -DOS64_E_NO_MEMORY;
    }

    k->made    = true;
    k->holders = (uint8_t)(1u << i);
    return 0;
}

DOS64_KERNEL_API void dos64k_bluetooth_release(dos64_bluetooth_client *client, uint32_t link)
{
    int         i = client_index(client);
    known_link *k = known_of(link);

    if(i < 0 || !k) return;

    k->holders &= (uint8_t)~(1u << i);
    k->tell &= (uint8_t)~(1u << i);

    // Its channels on the connection go with it.
    for(int c = 0; c < CHANNELS; c++)
        if(channels[c].client == i && channels[c].link == link)
        {
            bt_l2cap_close(link, channels[c].cid);
            channels[c] = (channel){.client = -1};
        }

    if(!k->holders && k->made)
    {
        k->made = false;
        bt_disconnect(link, HCI_ERROR_REMOTE_USER);
    }
}

DOS64_KERNEL_API bool dos64k_bluetooth_link_info(uint32_t link, dos64_bluetooth_link *out)
{
    bt_link_info info;

    if(!out || !bt_link_info_get(link, &info)) return false;

    *out =
        (dos64_bluetooth_link){.controller = info.controller,
                               .type = !info.le                                    ? DOS64_BLUETOOTH_ADDRESS_BREDR
                                       : info.address_type == BT_ADDRESS_LE_RANDOM ? DOS64_BLUETOOTH_ADDRESS_LE_RANDOM
                                                                                   : DOS64_BLUETOOTH_ADDRESS_LE_PUBLIC,
                               .incoming = info.incoming};
    reversed(out->address, info.address);

    // An LE device that changes its address is known by the address it was paired with, as the paired list has it.
    controller *c = bt_controller_at((uint64_t)info.controller);
    bt_bond     bond;

    if(info.le && c && bt_security_bond(c, info.address, &bond))
    {
        reversed(out->address, bond.address);
        out->type = bond.random ? DOS64_BLUETOOTH_ADDRESS_LE_RANDOM : DOS64_BLUETOOTH_ADDRESS_LE_PUBLIC;
    }

    return true;
}

DOS64_KERNEL_API int dos64k_bluetooth_listen(dos64_bluetooth_client *client, uint16_t psm)
{
    int i = client_index(client), free = -1;

    if(i < 0 || !psm) return -DOS64_E_INVALID_PARAMETER;

    for(int l = 0; l < LISTENS; l++)
    {
        if(listens[l].psm == psm) return listens[l].client == i ? 0 : -DOS64_E_ALREADY_ASSIGNED;

        if(!listens[l].psm && free < 0) free = l;
    }

    if(free < 0) return -DOS64_E_NO_MEMORY;

    int status = bt_l2cap_listen(psm, false, &channel_ops, (void *)(intptr_t)i);

    if(status) return status;

    listens[free] = (listen_entry){.psm = psm, .client = i};
    return 0;
}

DOS64_KERNEL_API int dos64k_bluetooth_open(dos64_bluetooth_client *client, uint32_t link, uint16_t psm, uint16_t *cid)
{
    int i = client_index(client);

    if(i < 0 || !cid) return -DOS64_E_INVALID_PARAMETER;

    return bt_l2cap_open(link, psm, &channel_ops, (void *)(intptr_t)i, cid);
}

DOS64_KERNEL_API int dos64k_bluetooth_send(uint32_t link, uint16_t cid, const void *data, size_t length)
{
    int status = bt_l2cap_send(link, cid, data, length);

    if(status == -DOS64_E_WOULD_BLOCK)
    {
        channel *ch = channel_of(link, cid);

        if(ch) ch->busy = true;
    }

    return status;
}

DOS64_KERNEL_API int dos64k_bluetooth_queued(uint32_t link)
{
    bt_link_info info;

    if(!bt_link_info_get(link, &info)) return -DOS64_E_NOT_CONNECTED;

    controller *c = bt_controller_at((uint64_t)info.controller);
    int         n = 0;

    for(uint32_t i = c ? c->tx_head : 0; c && i != c->tx_tail; i++)
        if(c->tx[i % BT_TX_SLOTS].link == link) n++;

    return n;
}

DOS64_KERNEL_API int dos64k_bluetooth_close(uint32_t link, uint16_t cid) { return bt_l2cap_close(link, cid); }

// ----- LE's isochronous channels and ATT (D386)

bool bt_export_holds(uint32_t link)
{
    known_link *k = known_of(link);

    return k && k->holders;
}

void bt_export_iso_command(int owner, uint32_t tag, int status, const uint8_t *reply, size_t length)
{
    if(owner >= 0 && owner < CLIENTS && clients[owner] && HAS(clients[owner], command))
        clients[owner]->command(clients[owner]->context, tag, status, reply, length);
}

void bt_export_iso_event(int owner, int controller, const uint8_t *event, size_t length)
{
    for(int i = 0; i < CLIENTS; i++)
        if((owner < 0 || owner == i) && clients[i] && HAS(clients[i], iso_event))
            clients[i]->iso_event(clients[i]->context, controller, event, length);
}

void bt_export_iso_data(int owner, int controller, uint16_t handle, uint16_t sequence, uint8_t status,
                        const uint8_t *sdu, size_t length)
{
    if(owner >= 0 && owner < CLIENTS && clients[owner] && HAS(clients[owner], iso_received))
        clients[owner]->iso_received(clients[owner]->context, controller, handle, sequence, status, sdu, length);
}

/** The HID host's ATT tap: the PDUs go to the clients that hold the connection. */
static void att_tap(uint32_t link, const uint8_t *pdu, size_t length)
{
    known_link *k = known_of(link);

    for(int i = 0; k && i < CLIENTS; i++)
        if((k->holders & (1u << i)) && clients[i] && HAS(clients[i], att))
            clients[i]->att(clients[i]->context, link, pdu, length);
}

DOS64_KERNEL_API int dos64k_bluetooth_le_info(int controller_index, dos64_bluetooth_le_info *info)
{
    controller *c = controller_index >= 0 ? bt_controller_at((uint64_t)controller_index) : NULL;

    if(!info || info->size < offsetof(dos64_bluetooth_le_info, iso_host) + sizeof(bool))
        return -DOS64_E_INVALID_PARAMETER;

    if(!c) return -DOS64_E_NO_MORE_FILES;

    bt_iso_controller iso;

    bt_iso_info(c, &iso);
    base_memcpy(info->features, iso.features, 8);
    info->iso_mtu     = iso.iso_mtu;
    info->iso_packets = iso.iso_packets;
    info->iso_host    = iso.iso_host;
    return 0;
}

DOS64_KERNEL_API int dos64k_bluetooth_iso_command(dos64_bluetooth_client *client, int controller_index, uint16_t opcode,
                                                  const void *parameters, uint8_t length, uint32_t tag)
{
    int         i = client_index(client);
    controller *c = controller_index >= 0 ? bt_controller_at((uint64_t)controller_index) : NULL;

    if(i < 0 || (length && !parameters) || length > BT_QUEUED_PARAMS) return -DOS64_E_INVALID_PARAMETER;

    if(!c) return -DOS64_E_NO_MORE_FILES;

    // The tap is set as the first client uses LE: the HID host keeps every PDU to itself until then.
    bt_hid_att_tap(att_tap);
    return bt_iso_command(c, i, opcode, parameters, length, tag);
}

DOS64_KERNEL_API int dos64k_bluetooth_link_handle(uint32_t link)
{
    bt_link_info info;

    return bt_link_info_get(link, &info) ? info.handle : -DOS64_E_NOT_CONNECTED;
}

DOS64_KERNEL_API int dos64k_bluetooth_iso_send(int controller_index, uint16_t handle, uint16_t sequence,
                                               const void *sdu, size_t length)
{
    controller *c = controller_index >= 0 ? bt_controller_at((uint64_t)controller_index) : NULL;

    if(!c) return -DOS64_E_NO_MORE_FILES;

    if(!sdu && length) return -DOS64_E_INVALID_PARAMETER;

    return bt_iso_send(c, handle, sequence, sdu, length);
}

DOS64_KERNEL_API int dos64k_bluetooth_att_mtu(uint32_t link)
{
    bt_link_info info;

    if(!bt_link_info_get(link, &info) || !info.le) return -DOS64_E_NOT_CONNECTED;

    bt_hid_att_tap(att_tap);
    return bt_hid_att_mtu(link);
}

DOS64_KERNEL_API int dos64k_bluetooth_att_send(uint32_t link, const void *pdu, size_t length)
{ return bt_l2cap_send(link, L2CAP_CID_ATT, pdu, length); }

// ----- RFCOMM and the SDP records (D383)

static void rfcomm_opened(void *context, uint32_t dlc, uint32_t link, uint8_t channel, uint16_t mtu)
{
    dos64_bluetooth_rfcomm_client *client = context;

    if(client->opened) client->opened(client->context, dlc, link, channel, mtu);
}

static void rfcomm_closed(void *context, uint32_t dlc, int reason)
{
    dos64_bluetooth_rfcomm_client *client = context;

    if(client->closed) client->closed(client->context, dlc, reason);
}

static void rfcomm_received(void *context, uint32_t dlc, const uint8_t *data, size_t length)
{
    dos64_bluetooth_rfcomm_client *client = context;

    if(client->received) client->received(client->context, dlc, data, length);
}

static void rfcomm_modem(void *context, uint32_t dlc, uint8_t signals)
{
    dos64_bluetooth_rfcomm_client *client = context;

    if(client->modem) client->modem(client->context, dlc, signals);
}

static void rfcomm_sent(void *context, uint32_t dlc)
{
    dos64_bluetooth_rfcomm_client *client = context;

    if(client->sent) client->sent(client->context, dlc);
}

static const bt_rfcomm_ops rfcomm_ops = {.opened   = rfcomm_opened,
                                         .closed   = rfcomm_closed,
                                         .received = rfcomm_received,
                                         .modem    = rfcomm_modem,
                                         .sent     = rfcomm_sent};

static bool rfcomm_client_valid(const dos64_bluetooth_rfcomm_client *client)
{ return client && client->size >= sizeof(dos64_bluetooth_rfcomm_client); }

DOS64_KERNEL_API int dos64k_bluetooth_rfcomm_open(dos64_bluetooth_rfcomm_client *client, uint32_t link, uint8_t channel,
                                                  uint32_t *dlc)
{
    if(!rfcomm_client_valid(client)) return -DOS64_E_INVALID_PARAMETER;

    return bt_rfcomm_open(link, channel, &rfcomm_ops, client, dlc);
}

DOS64_KERNEL_API int dos64k_bluetooth_rfcomm_listen(dos64_bluetooth_rfcomm_client *client, uint8_t channel)
{
    if(!rfcomm_client_valid(client)) return -DOS64_E_INVALID_PARAMETER;

    return bt_rfcomm_listen(channel, &rfcomm_ops, client);
}

DOS64_KERNEL_API void dos64k_bluetooth_rfcomm_unlisten(dos64_bluetooth_rfcomm_client *client, uint8_t channel)
{
    if(rfcomm_client_valid(client) && bt_rfcomm_listener(channel) == client) bt_rfcomm_unlisten(channel);
}

DOS64_KERNEL_API int dos64k_bluetooth_rfcomm_send(uint32_t dlc, const void *data, size_t length)
{ return bt_rfcomm_send(dlc, data, length); }

DOS64_KERNEL_API int dos64k_bluetooth_rfcomm_modem(uint32_t dlc, uint8_t signals)
{ return bt_rfcomm_modem(dlc, signals); }

DOS64_KERNEL_API int dos64k_bluetooth_rfcomm_close(uint32_t dlc) { return bt_rfcomm_close(dlc); }

DOS64_KERNEL_API int dos64k_bluetooth_sdp_add(const void *record, size_t length, uint32_t *handle)
{ return bt_sdp_add(record, length, handle); }

DOS64_KERNEL_API int dos64k_bluetooth_sdp_remove(uint32_t handle) { return bt_sdp_remove(handle); }

// ----- Synchronous links (D383)

static void sco_connected(void *context, uint32_t sco, int status)
{
    dos64_bluetooth_sco_client *client = context;

    if(client->connected) client->connected(client->context, sco, status);
}

static void sco_disconnected(void *context, uint32_t sco, uint8_t reason)
{
    dos64_bluetooth_sco_client *client = context;

    if(client->disconnected) client->disconnected(client->context, sco, reason);
}

static void sco_fill(void *context, uint32_t sco, uint8_t *data, size_t length)
{
    dos64_bluetooth_sco_client *client = context;

    if(client->fill) client->fill(client->context, sco, data, length);
}

static void sco_received(void *context, uint32_t sco, const uint8_t *data, size_t length)
{
    dos64_bluetooth_sco_client *client = context;

    if(client->received) client->received(client->context, sco, data, length);
}

static const bt_sco_ops sco_ops = {
    .connected = sco_connected, .disconnected = sco_disconnected, .fill = sco_fill, .received = sco_received};

DOS64_KERNEL_API int dos64k_bluetooth_sco_open(dos64_bluetooth_sco_client *client, uint32_t link, uint32_t flags,
                                               uint32_t *sco)
{
    if(!client || client->size < sizeof(dos64_bluetooth_sco_client)) return -DOS64_E_INVALID_PARAMETER;

    return bt_sco_open(link, flags & DOS64_BLUETOOTH_SCO_TRANSPARENT, &sco_ops, client, sco);
}

DOS64_KERNEL_API int dos64k_bluetooth_sco_accept(dos64_bluetooth_sco_client *client, uint32_t link, uint32_t flags)
{
    if(client && client->size < sizeof(dos64_bluetooth_sco_client)) return -DOS64_E_INVALID_PARAMETER;

    return bt_sco_accept(link, flags & DOS64_BLUETOOTH_SCO_TRANSPARENT, client ? &sco_ops : NULL, client);
}

DOS64_KERNEL_API int dos64k_bluetooth_sco_close(uint32_t sco) { return bt_sco_close(sco); }

DOS64_KERNEL_API bool dos64k_bluetooth_sco_info(uint32_t sco, uint32_t *link, bool *esco, uint8_t *air_mode)
{ return bt_sco_info(sco, link, esco, air_mode); }