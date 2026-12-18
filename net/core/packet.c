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
 * @file packet.c
 * @brief Packet channels: raw Ethernet frames on a card under an address of their own, for the VDM (D132).
 *
 * A channel has its own MAC address on a card, derived from the card's, and receives what is sent to it, with every
 * broadcast and multicast; the card is promiscuous while a channel is open on it. Frames between a channel and the
 * kernel's stack, or between two channels, never go on the wire: the card would not give them back.
 */

#include <base/string.h>
#include <dos64/syscalls.h>

#include "core/syscall.h"
#include "mm/kheap.h"
#include "netif.h"
#include "packet.h"
#include "proc/process.h"

#define CHANNELS       4
#define CHANNEL_FRAMES 32

typedef struct
{
    uint16_t length;
    uint8_t  data[NETIF_FRAME_MAX];
} channel_frame;

typedef struct
{
    bool           used;
    int            interface;
    uint64_t       owner;
    uint8_t        mac[6];
    channel_frame *frames;  ///< CHANNEL_FRAMES, in a ring.
    uint32_t       head, count;
} channel;

static channel channels[CHANNELS];

static uint64_t owner_id(void)
{
    process *p = process_current();

    return p ? p->id : 0;
}

static channel *get(int64_t number)
{
    if(number < 0 || number >= CHANNELS || !channels[number].used || channels[number].owner != owner_id()) return NULL;

    return &channels[number];
}

static void enqueue(channel *c, const uint8_t *frame, size_t length)
{
    // A full queue loses the oldest frame, as a card's ring would lose the newest: what is late matters less.
    if(c->count == CHANNEL_FRAMES)
    {
        c->head = (c->head + 1) % CHANNEL_FRAMES;
        c->count--;
    }

    channel_frame *f = &c->frames[(c->head + c->count) % CHANNEL_FRAMES];

    f->length = (uint16_t)length;
    base_memcpy(f->data, frame, length);
    c->count++;
}

bool packet_deliver(int index, const uint8_t *frame, size_t length, int except)
{
    bool others = true;

    for(int n = 0; n < CHANNELS; n++)
    {
        channel *c = &channels[n];

        if(!c->used || c->interface != index || n == except) continue;

        if(frame[0] & 1)
            enqueue(c, frame, length);
        else if(!base_memcmp(frame, c->mac, 6))
        {
            enqueue(c, frame, length);
            others = false;
        }
    }

    return others;
}

static void close_channel(channel *c)
{
    if(netif_get(c->interface)) netif_set_promiscuous(c->interface, false);

    kfree(c->frames);
    *c = (channel){0};
}

void packet_interface_removed(int index)
{
    // The channels stay, for their programs to close, but neither send nor receive any more.
    for(int n = 0; n < CHANNELS; n++)
        if(channels[n].used && channels[n].interface == index)
        {
            channels[n].interface = -1;
            channels[n].count     = 0;
        }
}

void packet_process_ended(uint64_t owner)
{
    for(int n = 0; n < CHANNELS; n++)
        if(channels[n].used && channels[n].owner == owner) close_channel(&channels[n]);
}

static int64_t sys_open(syscall_frame *frame)
{
    int               index  = (int)SYSCALL_ARG0(frame);
    dos64_net_device *device = netif_get(index);
    uint32_t          size;
    int64_t           r = user_read(&size, (void *)SYSCALL_ARG1(frame), sizeof(size));

    if(r < 0) return r;

    if(size < sizeof(size)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(!device) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    int n = 0;

    while(n < CHANNELS && channels[n].used) n++;

    if(n == CHANNELS) return SYSCALL_ERROR(DOS64_E_TOO_MANY_OPEN);

    channel *c = &channels[n];

    c->frames = kmalloc(sizeof(channel_frame) * CHANNEL_FRAMES);

    if(!c->frames) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    c->used      = true;
    c->interface = index;
    c->owner     = owner_id();
    c->head = c->count = 0;

    // The card's address, made locally administered, with a byte the channel's own: unique on the card.
    base_memcpy(c->mac, device->mac, 6);
    c->mac[0] |= 0x02;
    c->mac[3] ^= (uint8_t)(0x80 | n);

    dos64_net_packet_info info = {.size = sizeof(info), .mtu = device->mtu};

    base_memcpy(info.mac, c->mac, 6);
    r = user_write((void *)SYSCALL_ARG1(frame), &info, size < sizeof(info) ? size : sizeof(info));

    if(r < 0)
    {
        kfree(c->frames);
        *c = (channel){0};
        return r;
    }

    netif_set_promiscuous(index, true);
    return n;
}

static int64_t sys_close(syscall_frame *frame)
{
    channel *c = get((int64_t)SYSCALL_ARG0(frame));

    if(!c) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    close_channel(c);
    return 0;
}

static int64_t sys_send(syscall_frame *frame)
{
    channel *c      = get((int64_t)SYSCALL_ARG0(frame));
    uint64_t length = SYSCALL_ARG2(frame);

    if(!c) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    dos64_net_device *device = netif_get(c->interface);

    if(!device) return SYSCALL_ERROR(DOS64_E_NOT_READY);

    if(length < 14 || length > 14u + device->mtu || length > NETIF_FRAME_MAX)
        return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    static uint8_t data[NETIF_FRAME_MAX];
    int64_t        r = user_read(data, (const void *)SYSCALL_ARG1(frame), length);

    if(r < 0) return r;

    base_memcpy(data + 6, c->mac, 6);

    // To another channel, to the kernel's stack, or out; broadcasts and multicasts everywhere.
    bool wire = packet_deliver(c->interface, data, length, (int)(c - channels));

    if(!base_memcmp(data, device->mac, 6))
    {
        netif_deliver(c->interface, data, length);
        return 0;
    }

    if(data[0] & 1) netif_deliver(c->interface, data, length);

    if(wire && !netif_transmit_raw(c->interface, data, length)) return SYSCALL_ERROR(DOS64_E_NOT_READY);

    return 0;
}

static int64_t sys_receive(syscall_frame *frame)
{
    channel *c    = get((int64_t)SYSCALL_ARG0(frame));
    uint64_t size = SYSCALL_ARG2(frame);

    if(!c) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    if(c->count == 0) return 0;

    channel_frame *f      = &c->frames[c->head];
    size_t         length = f->length < size ? f->length : size;
    int64_t        r      = user_write((void *)SYSCALL_ARG1(frame), f->data, length);

    if(r < 0) return r;

    c->head = (c->head + 1) % CHANNEL_FRAMES;
    c->count--;
    return (int64_t)length;
}

void packet_syscalls_init(void)
{
    syscall_register(DOS64_SYS_NET_PACKET_OPEN, sys_open);
    syscall_register(DOS64_SYS_NET_PACKET_CLOSE, sys_close);
    syscall_register(DOS64_SYS_NET_PACKET_SEND, sys_send);
    syscall_register(DOS64_SYS_NET_PACKET_RECEIVE, sys_receive);
}