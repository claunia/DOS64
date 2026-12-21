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
 * handshake is done, a connection to lockdown asks the iPhone's type, its UDID, its name and its version of iOS.
 */

#include "lockdown.h"
#include "pairing.h"
#include "usbmux.h"
#include "usbnet.h"

#define IPHONES_MAX 4
#define RING_SLOTS  8

/** What the driver asks lockdown, in turn, once connected. */
enum step
{
    STEP_TYPE,
    STEP_UDID,
    STEP_NAME,
    STEP_VERSION,
    STEP_KEY,
    STEP_DONE,
};

struct iphone
{
    dos64_usb_device  *usb;
    char               name[24];
    u8                 in, out;
    u16                out_max_packet;
    bool               gone;        ///< Unplugged: deferred work that is still queued does nothing.
    bool               queued;      ///< Its ring's work is queued.
    usbmux_connection *connection;  ///< To lockdown.
    enum step          step;
    char               udid[48], device_name[64], version[16];
    u32                unsent_at, unsent_end;  ///< What the iPhone's window did not take yet, in unsent.
    u8                 unsent[LOCKDOWN_OUT_MAX];
    u32                ring_length[RING_SLOTS];
    volatile unsigned  ring_head, ring_tail;
    u8                 ring[RING_SLOTS][USBMUX_MTU];
    usbmux             mux;
    lockdown           lockdown;
};

static struct iphone *iphones[IPHONES_MAX];

static struct iphone *find_iphone(dos64_usb_device *usb)
{
    for(int i = 0; i < IPHONES_MAX; i++)
        if(iphones[i] && iphones[i]->usb == usb) return iphones[i];

    return NULL;
}

static bool same(const char *a, const char *b)
{
    while(*a && *a == *b) a++, b++;

    return *a == *b;
}

static void set_text(char *to, size_t size, const char *from) { strscpy(to, from ? from : "", size); }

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

/** Sends what the iPhone's window takes of what is left: false when the connection failed. */
static bool flush(struct iphone *p)
{
    if(!p->connection || p->unsent_at == p->unsent_end) return true;

    int32_t sent = usbmux_send(p->connection, p->unsent + p->unsent_at, p->unsent_end - p->unsent_at);

    if(sent < 0) return false;

    p->unsent_at += (u32)sent;

    if(p->unsent_at == p->unsent_end) p->unsent_at = p->unsent_end = 0;

    return true;
}

/** lockdown's bytes to the connection: those its window does not take wait for it to be writable. */
static bool lockdown_send(void *context, const uint8_t *data, uint32_t length)
{
    struct iphone *p = context;

    if(!p->connection || length > sizeof(p->unsent) - p->unsent_end) return false;

    memcpy(p->unsent + p->unsent_end, data, length);
    p->unsent_end += length;
    return flush(p);
}

/** Asks lockdown the next thing, in turn: false when it could not be asked. */
static bool ask(struct iphone *p)
{
    switch(p->step)
    {
        case STEP_TYPE:
            return lockdown_query_type(&p->lockdown);
        case STEP_UDID:
            return lockdown_get_value(&p->lockdown, NULL, "UniqueDeviceID");
        case STEP_NAME:
            return lockdown_get_value(&p->lockdown, NULL, "DeviceName");
        case STEP_VERSION:
            return lockdown_get_value(&p->lockdown, NULL, "ProductVersion");
        case STEP_KEY:
            return lockdown_get_value(&p->lockdown, NULL, "DevicePublicKey");
        case STEP_DONE:
            break;
    }

    return true;
}

/** "YYYYMMDDhhmmss" of @p t, @p years later. */
static void certificate_date(char out[15], const dos64_date_time *t, int years)
{
    dos64k_format(out, 15, "%04u%02u%02u%02u%02u%02u", (unsigned)(t->year + years), t->month, t->day, t->hour,
                  t->minute, t->second);
}

/** Makes a pairing record for the iPhone whose DevicePublicKey is in @p reply's Value, and says how long it took. */
static void make_record(struct iphone *p, const plist_node *reply)
{
    const plist_node *value = plist_get(reply, "Value");
    dos64_date_time   now;
    char              not_before[15], not_after[15];

    if(!value || value->type != PLIST_DATA)
    {
        dos64k_log("%s: the iPhone gives no DevicePublicKey", p->name);
        return;
    }

    if(!dos64k_date_time(&now)) now = (dos64_date_time){2026, 1, 1, 0, 0, 0};

    // A day earlier, as the clock is local time and the iPhone's UTC.
    if(now.day > 1)
        now.day--;
    else
        now.month = now.month > 1 ? now.month - 1 : 12, now.day = 28, now.year -= now.month == 12;

    certificate_date(not_before, &now, 0);
    certificate_date(not_after, &now, 10);

    pairing_record *record = dos64k_alloc(sizeof(*record));
    uint64_t        start  = dos64k_ticks();

    if(!record) return;

    int r = pairing_make(record, value->data, value->length, not_before, not_after, iphone_random, NULL);

    if(r)
        dos64k_log("%s: the pairing keys could not be made: mbedTLS error -0x%04x", p->name, (unsigned)-r);
    else
        dos64k_log("%s: pairing keys made in %llu ms, the device's certificate %u bytes", p->name,
                   (unsigned long long)(dos64k_ticks() - start), (unsigned)strlen(record->device_certificate));

    dos64k_free(record);
}

static void lockdown_answered(void *context, const char *request, const plist_node *reply, const char *error)
{
    struct iphone *p = context;

    if(error)
    {
        dos64k_log("%s: lockdown's %s failed: %s", p->name, request, error);
        return;
    }

    const char *value = plist_get_string(reply, p->step == STEP_TYPE ? "Type" : "Value");

    switch(p->step)
    {
        case STEP_TYPE:
            if(!value || !same(value, "com.apple.mobile.lockdown"))
            {
                dos64k_log("%s: lockdown's type is %s, not an iPhone's that runs", p->name, value ? value : "none");
                return;
            }

            break;
        case STEP_UDID:
            set_text(p->udid, sizeof(p->udid), value);
            break;
        case STEP_NAME:
            set_text(p->device_name, sizeof(p->device_name), value);
            break;
        case STEP_VERSION:
            set_text(p->version, sizeof(p->version), value);
            dos64k_log("%s: iPhone \"%s\", iOS %s, UDID %s", p->name, p->device_name, p->version, p->udid);
            break;
        case STEP_KEY:
            make_record(p, reply);
            break;
        case STEP_DONE:
            return;
    }

    p->step++;

    if(!ask(p)) dos64k_log("%s: lockdown could not be asked", p->name);
}

static void connected(void *context, usbmux_connection *c, bool accepted)
{
    struct iphone *p = context;

    (void)c;

    if(!accepted)
    {
        p->connection = NULL;
        dos64k_log("%s: lockdown refused the connection", p->name);
        return;
    }

    p->step = STEP_TYPE;

    if(!ask(p)) dos64k_log("%s: lockdown could not be asked", p->name);
}

static void received(void *context, usbmux_connection *c, const uint8_t *data, uint32_t length)
{
    struct iphone *p = context;

    (void)c;
    lockdown_input(&p->lockdown, data, length);
}

static void writable(void *context, usbmux_connection *c)
{
    struct iphone *p = context;

    (void)c;

    if(!flush(p)) dos64k_log("%s: lockdown's request could not be sent", p->name);
}

static void closed(void *context, usbmux_connection *c)
{
    struct iphone *p = context;

    (void)c;
    p->connection = NULL;
    p->unsent_at = p->unsent_end = 0;
    lockdown_reset(&p->lockdown);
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

    usbmux_handler h = {
        .context   = p,
        .connected = connected,
        .received  = received,
        .writable  = writable,
        .closed    = closed,
    };

    lockdown_host host = {
        .context  = p,
        .send     = lockdown_send,
        .answered = lockdown_answered,
    };

    lockdown_init(&p->lockdown, &host, "DOS64");
    p->connection = usbmux_connect(&p->mux, LOCKDOWN_PORT, &h);

    if(!p->connection) dos64k_log("%s: no connection to lockdown could be opened", p->name);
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