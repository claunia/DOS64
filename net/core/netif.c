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
 * @file netif.c
 * @brief The kernel's network interfaces: the cards loadable drivers add (D128).
 *
 * A driver registers each card with dos64k_net_register(); the kernel names it ethN, applies its NET.CFG link section
 * (NODE ADDRESS, MTU), opens it and hands what it receives to the stack. Frames the card has no room for wait in a
 * short queue until the driver says it has room again.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>
#include <net/addr.h>

#include "core/log.h"
#include "fs/drives.h"
#include "fs/vfs.h"
#include "ipstack.h"
#include "mm/kheap.h"
#include "netif.h"
#include "packet.h"

/**
 * Frames that wait while a card is busy. A Wi-Fi card takes none while a frame it received is being handled, so what
 * answers that frame waits here: the 45 fragments of the largest datagram, or the segments an ACK lets TCP send, of
 * a window of 256 KiB.
 */
#define QUEUE_FRAMES     256
#define NETCFG_MAX_BYTES 65536

typedef struct
{
    uint16_t length;
    uint8_t  data[NETIF_FRAME_MAX];
} queued_frame;

typedef struct
{
    dos64_net_device *device;
    netif_stats       stats;
    bool              carrier;
    bool              down;   ///< The card said its link went down: what the stack sends meanwhile is dropped.
    queued_frame     *queue;  ///< QUEUE_FRAMES frames, in a ring.
    uint32_t          head, count;
    uint32_t          promiscuous;  ///< How many want the card promiscuous.
} netif;

static netif          interfaces[NETIF_MAX];
static netif_receiver receiver;
static netcfg         config;
static bool           config_read;

static void config_error(void *context, unsigned line, const char *message)
{
    (void)context;
    klog("net", "NET.CFG line %u: %s", line, message);
}

/**
 * Reads NET.CFG into @p config, on top of the defaults, its errors told to @p error when it is not NULL, and with
 * @p log what it holds logged. False when it is not there or cannot be read.
 */
static bool read_config(netcfg *config, netcfg_error error, bool log)
{
    netcfg_default(config);

    int boot = drives_boot();

    if(boot < 0) return false;

    char       path[] = "?:\\DOS64\\NET.CFG";
    fs_volume *volume;
    fs_entry   entry;
    size_t     length;
    bool       read = false;

    path[0] = (char)('A' + boot);

    if(vfs_lookup(path, &volume, &entry) != FS_OK || entry.size > NETCFG_MAX_BYTES)
    {
        if(log) klog("net", "no %s: every card, by DHCP", path);

        return false;
    }

    char *text = kmalloc((size_t)entry.size + 1);

    if(text && vfs_read_file(path, text, (size_t)entry.size, &length) == FS_OK)
    {
        unsigned errors = netcfg_parse(text, length, config, error, NULL);

        read = true;

        if(log && config->every_card)
            klog("net", "%s: %u link sections, every card by DHCP, %u Wi-Fi networks, %u errors", path,
                 config->link_count, config->wifi_count, errors);
        else if(log)
            klog("net", "%s: %u link sections, %u TCP/IP sections, %u Wi-Fi networks, %u errors", path,
                 config->link_count, config->tcpip_count, config->wifi_count, errors);

        // The passphrases are kept in the configuration only.
        base_memset(text, 0, length);
    }
    else if(log)
        klog("net", "cannot read %s", path);

    kfree(text);
    return read;
}

const netcfg *netif_config(void)
{
    if(config_read) return &config;

    config_read = true;
    read_config(&config, config_error, true);
    return &config;
}

bool netif_read_config(netcfg *config) { return read_config(config, NULL, false); }

void netif_set_receiver(netif_receiver r) { receiver = r; }

dos64_net_device *netif_get(int index) { return index >= 0 && index < NETIF_MAX ? interfaces[index].device : NULL; }

bool netif_carrier(int index) { return netif_get(index) && interfaces[index].carrier; }

const netif_stats *netif_stats_of(int index) { return netif_get(index) ? &interfaces[index].stats : NULL; }

/** Notes a frame the card could not send: the first three in the log, then one in a hundred. */
static void transmit_failed(netif *i, int error)
{
    i->stats.tx_errors++;

    if(i->stats.tx_errors <= 3 || i->stats.tx_errors % 100 == 0)
        klog("net", "%s: the card could not send a frame (error %d), %llu so far", i->device->name, -error,
             (unsigned long long)i->stats.tx_errors);
}

/** Sends what waits in the queue while the card takes it. */
static void flush(netif *i)
{
    while(i->count)
    {
        queued_frame *f = &i->queue[i->head];
        int           r = i->device->transmit(i->device->context, f->data, f->length);

        if(r == -DOS64_E_NOT_READY) return;

        if(r < 0)
            transmit_failed(i, r);
        else
        {
            i->stats.tx_packets++;
            i->stats.tx_bytes += f->length;
        }

        i->head = (i->head + 1) % QUEUE_FRAMES;
        i->count--;
    }
}

bool netif_transmit(int index, const void *frame, size_t length)
{
    // The packet channels' frames stay in the computer.
    if(length >= 14 && length <= NETIF_FRAME_MAX && netif_get(index) && !packet_deliver(index, frame, length, -1))
        return true;

    return netif_transmit_raw(index, frame, length);
}

bool netif_transmit_raw(int index, const void *frame, size_t length)
{
    dos64_net_device *device = netif_get(index);

    if(!device) return false;

    netif *i = &interfaces[index];

    if(length > NETIF_FRAME_MAX || length < 14)
    {
        i->stats.tx_dropped++;
        return false;
    }

    // A link down takes nothing: a DHCP release as a Wi-Fi network is left is no failure of the card.
    if(i->down)
    {
        i->stats.tx_dropped++;
        return false;
    }

    // Frames go in order: after those waiting.
    if(i->count == 0)
    {
        int r = device->transmit(device->context, frame, length);

        if(r >= 0)
        {
            i->stats.tx_packets++;
            i->stats.tx_bytes += length;
            return true;
        }

        if(r != -DOS64_E_NOT_READY)
        {
            transmit_failed(i, r);
            return false;
        }
    }

    if(i->count == QUEUE_FRAMES)
    {
        i->stats.tx_dropped++;
        return false;
    }

    queued_frame *f = &i->queue[(i->head + i->count) % QUEUE_FRAMES];

    f->length = (uint16_t)length;
    base_memcpy(f->data, frame, length);
    i->count++;
    return true;
}

void netif_deliver(int index, const void *frame, size_t length)
{
    if(receiver && netif_get(index)) receiver(index, frame, length);
}

void netif_set_promiscuous(int index, bool on)
{
    dos64_net_device *device = netif_get(index);

    if(!device) return;

    netif   *i   = &interfaces[index];
    uint32_t was = i->promiscuous;

    if(on)
        i->promiscuous++;
    else if(i->promiscuous)
        i->promiscuous--;

    if((was == 0) == (i->promiscuous == 0)) return;

    klog("net", "%s: promiscuous %s", device->name, i->promiscuous ? "on" : "off");

    if(device->set_promiscuous) device->set_promiscuous(device->context, i->promiscuous != 0);
}

DOS64_KERNEL_API int dos64k_net_register(dos64_net_device *device)
{
    if(!device || !device->transmit || !device->driver) return -DOS64_E_INVALID_PARAMETER;

    int index = 0;

    while(index < NETIF_MAX && interfaces[index].device) index++;

    if(index == NETIF_MAX) return -DOS64_E_TOO_MANY_OPEN;

    netif *i = &interfaces[index];

    *i       = (netif){0};
    i->queue = kmalloc(sizeof(queued_frame) * QUEUE_FRAMES);

    if(!i->queue) return -DOS64_E_NO_MEMORY;

    base_snprintf(device->name, sizeof(device->name), "eth%d", index);
    device->index = index;

    if(device->mtu == 0) device->mtu = 1500;

    const netcfg_link *link = netcfg_find_link(netif_config(), device->driver);

    if(link && link->node_address_set) base_memcpy(device->mac, link->node_address, 6);

    if(link && link->mtu && link->mtu < device->mtu) device->mtu = link->mtu;

    i->device = device;

    char mac[NET_MAC_TEXT];
    int  r = device->open ? device->open(device->context) : 0;

    if(r < 0)
    {
        klog("net", "%s (%s, %s): cannot open it, error %d", device->name, device->driver,
             net_format_mac(device->mac, mac), -r);
        kfree(i->queue);
        *i = (netif){0};
        return r;
    }

    klog("net", "%s: %s card %s, MTU %u", device->name, device->driver, net_format_mac(device->mac, mac), device->mtu);
    ipstack_interface_added(device);
    return index;
}

DOS64_KERNEL_API void dos64k_net_unregister(dos64_net_device *device)
{
    if(!device || netif_get(device->index) != device) return;

    netif *i = &interfaces[device->index];

    ipstack_interface_removed(device);
    packet_interface_removed(device->index);

    if(device->stop) device->stop(device->context);

    kfree(i->queue);
    *i = (netif){0};
    klog("net", "%s: taken away", device->name);
}

DOS64_KERNEL_API void dos64k_net_receive(dos64_net_device *device, const void *frame, size_t length)
{
    if(!device || netif_get(device->index) != device) return;

    netif *i = &interfaces[device->index];

    if(length < 14 || length > NETIF_FRAME_MAX)
    {
        i->stats.rx_dropped++;
        return;
    }

    i->stats.rx_packets++;
    i->stats.rx_bytes += length;

    if(!packet_deliver(device->index, frame, length, -1)) return;

    if(receiver)
        receiver(device->index, frame, length);
    else
        i->stats.rx_dropped++;
}

DOS64_KERNEL_API void dos64k_net_carrier(dos64_net_device *device, bool up)
{
    if(!device || netif_get(device->index) != device) return;

    netif *i = &interfaces[device->index];

    if(i->carrier != up) klog("net", "%s: link %s", device->name, up ? "up" : "down");

    i->carrier = up;
    i->down    = !up;
}

DOS64_KERNEL_API void dos64k_net_transmit_ready(dos64_net_device *device)
{
    if(device && netif_get(device->index) == device) flush(&interfaces[device->index]);
}