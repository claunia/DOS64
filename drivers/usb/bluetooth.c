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
 * @file bluetooth.c
 * @brief Bluetooth controllers' USB transport: interfaces of Bluetooth's class (E0h/01h/01h), each a controller of the
 * kernel's Bluetooth layer (D358, D359).
 *
 * Written from the Bluetooth Core Specification 5.4, volume 4, part B (the USB transport layer). HCI commands go on the
 * control endpoint, as class requests to the device; events come on the interrupt IN endpoint and ACL data on the
 * bulk IN endpoint, each in pieces of the endpoint's packets, which are put together by their headers' lengths; ACL
 * data goes out on the bulk OUT endpoint. The controller's second interface, whose isochronous endpoints carry SCO's
 * audio, is taken with it and left alone until HFP needs it.
 */

#include "bluetooth/bluetooth.h"
#include "bluetooth/hci.h"
#include "core.h"
#include "core/log.h"
#include "core/work.h"
#include "mm/kheap.h"

#define SEND_TIMEOUT 1000  ///< Milliseconds for an ACL packet to go out.
#define ACL_LISTEN   1024  ///< Bytes of each bulk IN transfer.

typedef struct
{
    usb_driver_instance instance;
    usb_device         *device;
    volatile bool       gone;
    volatile int        slot;  ///< The layer's, -1 until it has it.
    uint8_t             interface;
    uint8_t             events, acl_in, acl_out;
    volatile bool       bulk_events;  ///< A vendor's setup takes the bulk IN endpoint's packets as events (D377).
    hci_reassembly      event_stream, acl_stream, bulk_event_stream;
} btusb;

static void packet(void *context, uint8_t type, const uint8_t *data, size_t length)
{
    btusb *b = context;

    if(b->slot >= 0) bt_receive(b->slot, type, data, length);
}

static void events_in(void *context, const uint8_t *data, uint32_t length)
{
    btusb *b = context;

    if(!b->gone) hci_reassemble(&b->event_stream, data, length, packet, b);
}

static void acl_in(void *context, const uint8_t *data, uint32_t length)
{
    btusb *b = context;

    if(!b->gone) hci_reassemble(b->bulk_events ? &b->bulk_event_stream : &b->acl_stream, data, length, packet, b);
}

static void bulk_events(void *context, bool events)
{
    btusb *b = context;

    hci_reassembly_init(events ? &b->bulk_event_stream : &b->acl_stream, events ? HCI_EVENT_PACKET : HCI_ACL_PACKET);
    b->bulk_events = events;
}

static int send(void *context, uint8_t type, const uint8_t *data, size_t length)
{
    btusb *b = context;

    if(b->gone) return -1;

    // A command is a class request to the device, the packet its data stage.
    if(type == HCI_COMMAND_PACKET)
        return usb_control(b->device, USB_TYPE_CLASS, 0, 0, b->interface, (void *)data, (uint16_t)length) < 0 ? -1 : 0;

    // A vendor's setup sends some commands as Intel's bootloader takes them, on the bulk OUT endpoint (D377).
    if(type == HCI_ACL_PACKET || type == BT_TRANSPORT_BULK_COMMAND)
        return usb_transfer(b->device, b->acl_out, (void *)data, (uint32_t)length, SEND_TIMEOUT) < 0 ? -1 : 0;

    return -1;
}

static void free_btusb(void *argument) { kfree(argument); }

static void detach(usb_driver_instance *instance)
{
    btusb *b = (btusb *)instance;

    b->gone = true;

    if(b->slot >= 0) bt_controller_remove(b->slot);

    // After any work queued before, which may hold it.
    if(!work_defer(free_btusb, b)) klog("usb", "%s: Bluetooth controller's memory kept", b->device->name);
}

bool usb_bluetooth_probe(usb_device *d, const usb_interface *interface)
{
    if(interface->interface_class != 0xE0 || interface->subclass != 0x01 || interface->protocol != 0x01) return false;

    // The isochronous interface goes with the controller already taken.
    for(int i = 0; i < 8; i++)
        if(d->drivers[i] && d->drivers[i]->detach == detach) return true;

    const usb_endpoint *events = NULL, *in = NULL, *out = NULL;

    for(int i = 0; i < interface->endpoint_count; i++)
    {
        const usb_endpoint *e = &interface->endpoints[i];

        if(e->type == USB_ENDPOINT_INTERRUPT && (e->address & 0x80) && !events)
            events = e;
        else if(e->type == USB_ENDPOINT_BULK && (e->address & 0x80) && !in)
            in = e;
        else if(e->type == USB_ENDPOINT_BULK && !(e->address & 0x80) && !out)
            out = e;
    }

    int slot;

    for(slot = 0; slot < 8 && d->drivers[slot]; slot++) {}

    if(!events || !in || !out || slot == 8) return false;

    btusb *b = kzalloc(sizeof(*b));

    if(!b) return false;

    b->instance.detach = detach;
    b->device          = d;
    b->slot            = -1;
    b->interface       = interface->number;
    b->events          = events->address;
    b->acl_in          = in->address;
    b->acl_out         = out->address;
    hci_reassembly_init(&b->event_stream, HCI_EVENT_PACKET);
    hci_reassembly_init(&b->acl_stream, HCI_ACL_PACKET);

    if(!usb_configure_endpoint(d, events) || !usb_configure_endpoint(d, in) || !usb_configure_endpoint(d, out) ||
       !usb_listen(d, events->address, events->max_packet ? events->max_packet : 16, events_in, b))
    {
        klog("usb", "%s: Bluetooth controller's endpoints could not be set up", d->name);
        kfree(b);
        return false;
    }

    if(!usb_listen(d, in->address, ACL_LISTEN, acl_in, b))
    {
        // The event endpoint is listened to, and may still call: its memory stays, unused.
        b->gone = true;
        klog("usb", "%s: Bluetooth controller's bulk endpoint could not be listened to", d->name);
        return false;
    }

    d->drivers[slot] = &b->instance;

    bt_transport transport = {.name        = d->name,
                              .vendor      = d->descriptor.vendor,
                              .product     = d->descriptor.product,
                              .context     = b,
                              .send        = send,
                              .bulk_events = bulk_events};

    b->slot = bt_controller_add(&transport);
    klog("usb", "%s: Bluetooth controller", d->name);
    return true;
}