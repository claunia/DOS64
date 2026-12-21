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
 * @file iphone.c
 * @brief IPHETH.SYS's side of an iPhone that is not tethering: its management interface (FF/FE/02) and usbmux.
 *
 * IPHETH.SYS takes the management interface of each iPhone, which the USB core offers before the Ethernet interface,
 * and speaks usbmux on its bulk endpoints (usbmux.c). Its bulk IN endpoint is listened to: each transfer is copied
 * into a ring in the interrupt, and given to usbmux in deferred work, where packets are sent and waited for. Once the
 * handshake is done, a connection to lockdown asks the iPhone's type.
 */

#include "usbmux.h"
#include "usbnet.h"

#define IPHONES_MAX   4
#define RING_SLOTS    8
#define LOCKDOWN_PORT 62078

struct iphone
{
    dos64_usb_device  *usb;
    char               name[24];
    u8                 in, out;
    u16                out_max_packet;
    bool               gone;    ///< Unplugged: deferred work that is still queued does nothing.
    bool               queued;  ///< Its ring's work is queued.
    usbmux_connection *lockdown;
    u32                lockdown_length;  ///< Bytes of lockdown's answer gathered.
    u8                 lockdown_reply[4096];
    u32                ring_length[RING_SLOTS];
    volatile unsigned  ring_head, ring_tail;
    u8                 ring[RING_SLOTS][USBMUX_MTU];
    usbmux             mux;
};

static struct iphone *iphones[IPHONES_MAX];

static struct iphone *find_iphone(dos64_usb_device *usb)
{
    for(int i = 0; i < IPHONES_MAX; i++)
        if(iphones[i] && iphones[i]->usb == usb) return iphones[i];

    return NULL;
}

/** The first @p word in @p text, or NULL. */
static const char *find_text(const char *text, const char *word)
{
    for(; *text; text++)
    {
        size_t i = 0;

        while(word[i] && text[i] == word[i]) i++;

        if(!word[i]) return text;
    }

    return NULL;
}

static bool mux_send(void *context, const uint8_t *packet, uint32_t length)
{
    struct iphone *p = context;

    if(p->gone || dos64k_usb_transfer(p->usb, p->out, (void *)packet, length, 2000) != (int)length) return false;

    // A packet that fills its last USB packet is ended by one of no bytes.
    if(p->out_max_packet && length % p->out_max_packet == 0)
        return dos64k_usb_transfer(p->usb, p->out, (void *)packet, 0, 2000) == 0;

    return true;
}

static void mux_message(void *context, int type, const char *text, uint32_t length)
{
    struct iphone *p = context;

    dos64k_log("%s: the iPhone says (%d): %.*s", p->name, type, (int)length, text);
}

/** A lockdown request: its length, 4 bytes big-endian, then the XML property list. */
static void lockdown_request(struct iphone *p, const char *plist)
{
    u32 n         = (u32)strlen(plist);
    u8  length[4] = {(u8)(n >> 24), (u8)(n >> 16), (u8)(n >> 8), (u8)n};

    if(usbmux_send(p->lockdown, length, 4) != 4 || usbmux_send(p->lockdown, (const u8 *)plist, n) != (int32_t)n)
        dos64k_log("%s: lockdown's request could not be sent", p->name);
}

static void lockdown_connected(void *context, usbmux_connection *c, bool accepted)
{
    struct iphone *p = context;

    (void)c;

    if(!accepted)
    {
        p->lockdown = NULL;
        dos64k_log("%s: lockdown refused the connection", p->name);
        return;
    }

    dos64k_log("%s: connected to lockdown, port %u", p->name, LOCKDOWN_PORT);
    lockdown_request(p, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                        "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
                        "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                        "<plist version=\"1.0\">\n<dict>\n\t<key>Label</key>\n\t<string>DOS64</string>\n"
                        "\t<key>Request</key>\n\t<string>QueryType</string>\n</dict>\n</plist>\n");
}

static void lockdown_received(void *context, usbmux_connection *c, const uint8_t *data, uint32_t length)
{
    struct iphone *p = context;

    (void)c;

    u32 room = (u32)sizeof(p->lockdown_reply) - 1 - p->lockdown_length;

    if(length > room) length = room;

    memcpy(p->lockdown_reply + p->lockdown_length, data, length);
    p->lockdown_length += length;

    if(p->lockdown_length < 4) return;

    u32 want = (u32)p->lockdown_reply[0] << 24 | (u32)p->lockdown_reply[1] << 16 | (u32)p->lockdown_reply[2] << 8 |
               p->lockdown_reply[3];

    if(p->lockdown_length < 4 + want && p->lockdown_length < sizeof(p->lockdown_reply) - 1) return;

    p->lockdown_reply[p->lockdown_length] = 0;

    // The type is the string after the key Type.
    const char *type = find_text((const char *)p->lockdown_reply + 4, "<key>Type</key>");
    const char *from = type ? find_text(type, "<string>") : NULL;
    const char *to   = from ? find_text(from, "</string>") : NULL;

    if(from && to)
        dos64k_log("%s: lockdown's type is %.*s", p->name, (int)(to - from - 8), from + 8);
    else
        dos64k_log("%s: lockdown answered %u bytes without a type", p->name, (unsigned)want);

    p->lockdown_length = 0;
}

static void lockdown_closed(void *context, usbmux_connection *c)
{
    struct iphone *p = context;

    (void)c;
    p->lockdown = NULL;
    dos64k_log("%s: lockdown closed the connection", p->name);
}

static void mux_ready(void *context, int version)
{
    struct iphone *p = context;

    if(!version)
    {
        dos64k_log("%s: the iPhone speaks a version of usbmux other than 1 and 2", p->name);
        return;
    }

    dos64k_log("%s: usbmux version %d", p->name, version);

    usbmux_handler h = {
        .context   = p,
        .connected = lockdown_connected,
        .received  = lockdown_received,
        .closed    = lockdown_closed,
    };

    p->lockdown = usbmux_connect(&p->mux, LOCKDOWN_PORT, &h);

    if(!p->lockdown) dos64k_log("%s: no connection to lockdown could be opened", p->name);
}

/** The ring's transfers, given to usbmux, in deferred work. */
static void drain(void *context)
{
    struct iphone *p = context;

    p->queued = false;

    while(!p->gone && p->ring_tail != p->ring_head)
    {
        unsigned slot = p->ring_tail;

        usbmux_input(&p->mux, p->ring[slot], p->ring_length[slot]);
        p->ring_tail = (slot + 1) % RING_SLOTS;
    }
}

/** Each bulk IN transfer, in the interrupt: copied into the ring. The context is the iPhone's slot. */
static void mux_received(void *context, const uint8_t *data, uint32_t length)
{
    struct iphone *p = *(struct iphone *volatile *)context;

    if(!p || p->gone || length == 0 || length > USBMUX_MTU) return;

    unsigned next = (p->ring_head + 1) % RING_SLOTS;

    if(next == p->ring_tail)
    {
        dos64k_log("%s: usbmux's ring is full, a transfer is dropped", p->name);
        return;
    }

    memcpy(p->ring[p->ring_head], data, length);
    p->ring_length[p->ring_head] = length;
    wmb();
    p->ring_head = next;

    if(!p->queued)
    {
        p->queued = true;

        if(!dos64k_defer(drain, p)) p->queued = false;
    }
}

bool iphone_probe(dos64_usb_device *usb, const dos64_usb_interface *interface)
{
    const dos64_usb_endpoint *in = NULL, *out = NULL;

    for(int i = 0; i < interface->endpoint_count; i++)
    {
        const dos64_usb_endpoint *e = &interface->endpoints[i];

        if(e->type != 2) continue;

        if(e->address & 0x80)
            in = in ? in : e;
        else
            out = out ? out : e;
    }

    if(!in || !out)
    {
        dos64k_log("%s: the iPhone's management interface has no pair of bulk endpoints", interface->name);
        return false;
    }

    int slot = -1;

    for(int i = 0; i < IPHONES_MAX && slot < 0; i++)
        if(!iphones[i]) slot = i;

    if(slot < 0) return false;

    struct iphone *p = dos64k_alloc(sizeof(*p));

    if(!p) return false;

    p->usb            = usb;
    p->in             = in->address;
    p->out            = out->address;
    p->out_max_packet = out->max_packet;
    strscpy(p->name, interface->name, sizeof(p->name));

    if(!dos64k_usb_configure_endpoint(usb, in) || !dos64k_usb_configure_endpoint(usb, out))
    {
        dos64k_log("%s: the iPhone's management endpoints cannot be set up", p->name);
        dos64k_free(p);
        return false;
    }

    iphones[slot] = p;

    if(!dos64k_usb_listen(usb, p->in, USBMUX_MTU, mux_received, &iphones[slot]))
    {
        dos64k_log("%s: the iPhone's management endpoint cannot be listened to", p->name);
        iphones[slot] = NULL;
        dos64k_free(p);
        return false;
    }

    dos64k_log("%s: iPhone management interface %u: bulk IN %02x, bulk OUT %02x (%u bytes)", p->name, interface->number,
               p->in, p->out, p->out_max_packet);

    usbmux_host host = {
        .context = p,
        .send    = mux_send,
        .ready   = mux_ready,
        .message = mux_message,
    };

    if(!usbmux_start(&p->mux, &host)) dos64k_log("%s: usbmux's version could not be sent", p->name);

    return true;
}

static void free_iphone(void *context) { dos64k_free(context); }

void iphone_disconnect(dos64_usb_device *usb)
{
    struct iphone *p = find_iphone(usb);
    unsigned long  flags;

    if(!p) return;

    local_irq_save(flags);

    for(int i = 0; i < IPHONES_MAX; i++)
        if(iphones[i] == p) iphones[i] = NULL;

    p->gone = true;
    local_irq_restore(flags);

    usbmux_stop(&p->mux);

    // After any work of its ring that is queued already.
    if(!dos64k_defer(free_iphone, p))
        dos64k_log("%s: the iPhone's memory is left, as no work could be queued", p->name);
}