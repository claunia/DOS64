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
 * audio, is taken with it, in its alternate setting 0, until a synchronous link comes (D383): it is then put in the
 * alternate setting for one link and its air coding (2 for CVSD from 16-bit samples, 1 for transparent data; volume 4,
 * part B, 2.1.1), and an isochronous stream each way carries the SCO packets, three of the endpoint's packets each,
 * filled by the layer as each one goes out and put together as they come in.
 */

#include "bluetooth/bluetooth.h"
#include "bluetooth/hci.h"
#include "core.h"
#include "core/log.h"
#include "core/work.h"
#include "mm/kheap.h"

#define SEND_TIMEOUT 1000  ///< Milliseconds for an ACL packet to go out.
#define ACL_LISTEN   1024  ///< Bytes of each bulk IN transfer.
#define ISO_PACKETS  24    ///< Isochronous packets queued each way: 24 ms at full speed.
#define NO_INTERFACE 0xFF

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

    // The isochronous interface, of SCO's data (D383).
    uint8_t        iso_interface;  ///< Its number, NO_INTERFACE without one.
    uint8_t        iso_alternate;  ///< The alternate setting chosen, 0 while no link is up.
    uint8_t        iso_in, iso_out;
    uint16_t       iso_size;  ///< The bytes of each packet.
    hci_reassembly sco_stream;
    uint32_t       iso_received, iso_sent, iso_lost;  ///< Packets of the streams since they started, for the log.
} btusb;

static void packet_in(void *context, uint8_t type, const uint8_t *data, size_t length)
{
    btusb *b = context;

    if(b->slot >= 0) bt_receive(b->slot, type, data, length);
}

static void events_in(void *context, const uint8_t *data, uint32_t length)
{
    btusb *b = context;

    if(!b->gone) hci_reassemble(&b->event_stream, data, length, packet_in, b);
}

static void acl_in(void *context, const uint8_t *data, uint32_t length)
{
    btusb *b = context;

    if(!b->gone) hci_reassemble(b->bulk_events ? &b->bulk_event_stream : &b->acl_stream, data, length, packet_in, b);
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

// ----- SCO's isochronous streams (D383)

static void iso_in(void *context, usb_iso_packet *packet)
{
    btusb *b = context;

    if(b->gone || packet->status == USB_ISO_FRESH) return;

    // A packet lost leaves the SCO packet it was part of short: what follows starts a new one.
    if(packet->status != USB_ISO_OK)
    {
        b->iso_lost++;
        hci_reassembly_init(&b->sco_stream, HCI_SCO_PACKET);
        return;
    }

    b->iso_received++;

    if(packet->length) hci_reassemble(&b->sco_stream, packet->data, packet->length, packet_in, b);
}

static void iso_out(void *context, usb_iso_packet *packet)
{
    btusb *b = context;

    if(packet->status == USB_ISO_OK) b->iso_sent++;

    packet->length = b->gone || b->slot < 0 ? 0 : (uint32_t)bt_sco_transmit(b->slot, packet->data, b->iso_size);
}

static void iso_stop(btusb *b)
{
    if(b->iso_in) usb_iso_stop(b->device, b->iso_in);
    if(b->iso_out) usb_iso_stop(b->device, b->iso_out);

    if(b->iso_in || b->iso_out)
        klog("usb", "%s: Bluetooth SCO streams stopped: %u packets in, %u out, %u lost", b->device->name,
             b->iso_received, b->iso_sent, b->iso_lost);

    b->iso_in = b->iso_out = 0;
    b->iso_size            = 0;
}

static int sco(void *context, int links, bool transparent)
{
    btusb *b = context;

    if(b->gone || b->iso_interface == NO_INTERFACE) return -1;

    // The alternate settings of 16-bit CVSD for one, two and three links, and of transparent data (volume 4, part B,
    // 2.1.1).
    uint8_t alternate = !links ? 0 : transparent ? 1 : links == 1 ? 2 : links == 2 ? 4 : 5;

    if(alternate == b->iso_alternate && (b->iso_size || !alternate)) return b->iso_size;

    iso_stop(b);

    usb_interface setting;

    if(alternate &&
       !usb_config_setting(b->device->config, b->device->config_length, b->iso_interface, alternate, &setting))
    {
        klog("usb", "%s: Bluetooth controller has no isochronous alternate setting %u", b->device->name, alternate);
        return -1;
    }

    if(usb_control(b->device, USB_TYPE_INTERFACE, USB_REQUEST_SET_INTERFACE, alternate, b->iso_interface, NULL, 0) < 0)
    {
        klog("usb", "%s: Bluetooth controller refused isochronous alternate setting %u", b->device->name, alternate);
        b->iso_alternate = 0;
        return -1;
    }

    b->iso_alternate = alternate;

    if(!alternate) return 0;

    const usb_endpoint *in = NULL, *out = NULL;

    for(int i = 0; i < setting.endpoint_count; i++)
    {
        const usb_endpoint *e = &setting.endpoints[i];

        if(e->type != USB_ENDPOINT_ISOCHRONOUS) continue;

        if(e->address & 0x80)
            in = in ? in : e;
        else
            out = out ? out : e;
    }

    uint16_t size = in && out ? (in->max_packet < out->max_packet ? in->max_packet : out->max_packet) : 0;

    hci_reassembly_init(&b->sco_stream, HCI_SCO_PACKET);
    b->iso_size     = size;
    b->iso_received = b->iso_sent = b->iso_lost = 0;

    usb_iso_stream rx = {.endpoint    = in ? in->address : 0,
                         .packets     = ISO_PACKETS,
                         .packet_size = size,
                         .callback    = iso_in,
                         .context     = b};
    usb_iso_stream tx = {.endpoint    = out ? out->address : 0,
                         .packets     = ISO_PACKETS,
                         .packet_size = size,
                         .callback    = iso_out,
                         .context     = b};

    if(!size || !usb_configure_endpoint(b->device, in) || !usb_configure_endpoint(b->device, out) ||
       !usb_iso_start(b->device, &rx))
    {
        klog("usb", "%s: Bluetooth controller's isochronous endpoints could not be started", b->device->name);
        b->iso_size = 0;
        return -1;
    }

    b->iso_in = rx.endpoint;

    if(!usb_iso_start(b->device, &tx))
    {
        klog("usb", "%s: Bluetooth controller's isochronous OUT endpoint could not be started", b->device->name);
        iso_stop(b);
        return -1;
    }

    b->iso_out = tx.endpoint;
    klog("usb", "%s: Bluetooth SCO in alternate setting %u, packets of %u bytes each way (endpoints %02x, %02x)",
         b->device->name, alternate, size, b->iso_in, b->iso_out);
    return size;
}

static void free_btusb(void *argument) { kfree(argument); }

static void detach(usb_driver_instance *instance)
{
    btusb *b = (btusb *)instance;

    b->gone = true;
    iso_stop(b);

    if(b->slot >= 0) bt_controller_remove(b->slot);

    // After any work queued before, which may hold it.
    if(!work_defer(free_btusb, b)) klog("usb", "%s: Bluetooth controller's memory kept", b->device->name);
}

bool usb_bluetooth_probe(usb_device *d, const usb_interface *interface)
{
    if(interface->interface_class != 0xE0 || interface->subclass != 0x01 || interface->protocol != 0x01) return false;

    // The isochronous interface goes with the controller already taken, for SCO's data.
    for(int i = 0; i < 8; i++)
        if(d->drivers[i] && d->drivers[i]->detach == detach)
        {
            btusb *taken = (btusb *)d->drivers[i];

            if(taken->iso_interface == NO_INTERFACE) taken->iso_interface = interface->number;

            return true;
        }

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
    b->iso_interface   = NO_INTERFACE;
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
                              .bulk_events = bulk_events,
                              .sco         = sco};

    b->slot = bt_controller_add(&transport);
    klog("usb", "%s: Bluetooth controller", d->name);
    return true;
}