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
 * @file hub.c
 * @brief USB hubs: their ports, resets and hot-plugging.
 */

#include <base/format.h>
#include <base/string.h>

#include "arch/cpu.h"
#include "core.h"
#include "core/log.h"
#include "core/work.h"
#include "dev/timer.h"
#include "mm/kheap.h"

// Hub class requests and features.
#define HUB_GET_STATUS    0
#define HUB_CLEAR_FEATURE 1
#define HUB_SET_FEATURE   3
#define HUB_CLEAR_TT      8
#define HUB_SET_DEPTH     12
#define PORT_RESET        4
#define PORT_POWER        8
#define C_PORT_CONNECTION 16

#define STATUS_CONNECTION 0x0001
#define STATUS_ENABLE     0x0002
#define STATUS_LOW_SPEED  0x0200
#define STATUS_HIGH_SPEED 0x0400
#define CHANGE_CONNECTION 0x0001
#define CHANGE_RESET      0x0010
#define CHANGE_BH_RESET   0x0020  ///< SuperSpeed hubs: warm reset done.

#define TYPE_PORT_IN  (USB_TYPE_IN | USB_TYPE_CLASS | USB_TYPE_OTHER)
#define TYPE_PORT_OUT (USB_TYPE_CLASS | USB_TYPE_OTHER)
#define TYPE_HUB_IN   (USB_TYPE_IN | USB_TYPE_CLASS)
#define TYPE_HUB_OUT  USB_TYPE_CLASS

#define HUB_CLEAR_TT_TIMEOUT 250  ///< Milliseconds a hub has to clear a transaction translator's buffer.

#define HUB_WORK_ROUNDS 8  ///< Rounds of one hub_work call while changes keep coming: the next report brings the rest.

typedef struct
{
    usb_driver_instance instance;
    usb_device         *device;
    uint8_t             endpoint;
    bool                super;
    volatile bool       work_queued;
    bool                in_work;  ///< Waits run pending work: the hub's must not run inside itself.
    volatile uint32_t   pending;  ///< Bit 0: the hub changed, bit n: port n changed, from the status change reports.
    bool                stuck_logged;
    usb_port_retry      retries[USB_MAX_CHILDREN + 1];
} hub;

/** A port's status and changes; false when the hub does not answer. */
static bool port_status(hub *h, uint8_t port, uint16_t *status, uint16_t *change)
{
    uint16_t words[2];

    if(usb_control(h->device, TYPE_PORT_IN, HUB_GET_STATUS, 0, port, words, 4) < 4) return false;

    *status = words[0];
    *change = words[1];
    return true;
}

/**
 * Clears the changes a port reports, each with its C_ feature. On a USB 2 hub that is 16 plus the change's bit; a
 * SuperSpeed hub has its own for the warm reset (29), link state (25) and configuration error (26) changes. A change
 * not cleared is reported again and again.
 */
static void clear_changes(hub *h, uint8_t port, uint16_t change)
{
    static const uint8_t super_features[16] = {16, 0, 0, 19, 20, 29, 25, 26};

    for(int bit = 0; bit < 16; bit++)
    {
        if(!(change >> bit & 1)) continue;

        uint8_t feature = h->super ? super_features[bit] : (uint8_t)(16 + bit);

        if(feature) usb_control(h->device, TYPE_PORT_OUT, HUB_CLEAR_FEATURE, feature, port, NULL, 0);
    }
}

/** A change of the hub itself, its local power or an over-current: cleared (C_HUB_LOCAL_POWER 0, C_HUB_OVER_CURRENT 1).
 */
static void hub_changed(hub *h)
{
    uint16_t words[2];

    if(usb_control(h->device, TYPE_HUB_IN, HUB_GET_STATUS, 0, 0, words, 4) < 4) return;

    if(words[1] & 2) klog("usb", "%s: over-current", h->device->name);

    for(uint16_t bit = 0; bit < 2; bit++)
        if(words[1] >> bit & 1) usb_control(h->device, TYPE_HUB_OUT, HUB_CLEAR_FEATURE, bit, 0, NULL, 0);
}

/**
 * Waits without running deferred work: from a port's reset until the device has its address, other ports' work must
 * not run, or two devices could answer at address 0 at once.
 */
static void delay(uint32_t milliseconds)
{
    uint64_t until = timer_ticks() + milliseconds;

    while(timer_ticks() < until) cpu_pause();
}

/** Resets a port with a device and returns its speed, 0 when it does not come up. */
static uint8_t reset_port(hub *h, uint8_t port)
{
    uint16_t status, change;

    usb_control(h->device, TYPE_PORT_OUT, HUB_SET_FEATURE, PORT_RESET, port, NULL, 0);

    uint64_t until = timer_ticks() + 500;

    do
    {
        delay(10);

        if(!port_status(h, port, &status, &change)) return 0;
    } while(!(change & (CHANGE_RESET | CHANGE_BH_RESET)) && timer_ticks() < until);

    clear_changes(h, port, change);
    delay(USB_RESET_RECOVERY);

    if(!port_status(h, port, &status, &change) || !(status & STATUS_CONNECTION) || !(status & STATUS_ENABLE)) return 0;
    if(h->super) return USB_SPEED_SUPER;

    return status & STATUS_LOW_SPEED ? USB_SPEED_LOW : status & STATUS_HIGH_SPEED ? USB_SPEED_HIGH : USB_SPEED_FULL;
}

static void port_changed(hub *h, uint8_t port)
{
    usb_device *d = h->device;
    uint16_t    status, change;

    if(d->gone || !port_status(h, port, &status, &change)) return;

    clear_changes(h, port, change);

    // Gone, or gone and back between two looks, as a device that resets itself leaves the bus and comes back: the one
    // that was there is gone either way. A port still enabled kept its device, whatever change it tells.
    if(!(status & STATUS_CONNECTION) || ((change & CHANGE_CONNECTION) && !(status & STATUS_ENABLE)))
    {
        if(d->children[port])
        {
            klog("usb", "%s disconnected", d->children[port]->name);
            usb_remove(d->children[port]);
            d->children[port] = NULL;
        }

        if(!(status & STATUS_CONNECTION)) return;
    }

    // A device that does not work is tried only now and then (usb_port_retry).
    if(d->children[port] || !usb_port_may_try(&h->retries[port])) return;

    timer_sleep(100);  // The connection settles.

    if(d->gone || d->children[port]) return;

    uint8_t speed = reset_port(h, port);

    if(speed) d->children[port] = usb_enumerate(d->host, d, port, speed);

    char name[32];

    base_snprintf(name, sizeof(name), "%s.%u", d->name, port);
    usb_port_tried(&h->retries[port], d->children[port] != NULL, name);
}

static void hub_work(void *argument)
{
    hub *h = argument;

    h->work_queued = false;

    // Called inside itself, from a wait: the outer call sees the new bits.
    if(h->in_work) return;

    h->in_work = true;

    // Only what changed, a few rounds at most: a change that does not clear comes back with the next report, and the
    // rest of the system runs in between.
    for(int round = 0; round < HUB_WORK_ROUNDS && !h->device->gone; round++)
    {
        uint64_t flags   = cpu_save_flags_and_disable();
        uint32_t pending = h->pending;

        h->pending = 0;
        cpu_restore_flags(flags);

        if(!pending) break;

        if(pending & 1) hub_changed(h);

        for(uint8_t port = 1; port <= h->device->hub_ports && !h->device->gone; port++)
            if(pending >> port & 1) port_changed(h, port);

        if(round == HUB_WORK_ROUNDS - 1 && h->pending && !h->stuck_logged)
        {
            klog("usb", "%s: changes keep coming (%x)", h->device->name, h->pending);
            h->stuck_logged = true;
        }
    }

    h->in_work = false;
}

/** The status change endpoint: a bit for the hub and for each port that changed. */
static void changed(void *context, const uint8_t *data, uint32_t length)
{
    hub     *h    = context;
    uint32_t bits = 0;

    for(uint32_t i = 0; i < length && i < 4; i++) bits |= (uint32_t)data[i] << (8 * i);

    h->pending |= bits & ((2U << h->device->hub_ports) - 1);

    if(h->pending && !h->work_queued) h->work_queued = work_defer(hub_work, h);
}

static void detach(usb_driver_instance *instance) { kfree(instance); }

bool usb_hub_probe(usb_device *d, const usb_interface *interface)
{
    if(interface->interface_class != USB_CLASS_HUB || !interface->endpoint_count) return false;

    hub *h = kzalloc(sizeof(*h));

    if(!h) return false;

    h->instance.detach = detach;
    h->device          = d;
    h->endpoint        = interface->endpoints[0].address;
    h->super           = usb_speed_super(d->speed);

    uint8_t descriptor[16];
    uint8_t type = h->super ? USB_DESCRIPTOR_SS_HUB : USB_DESCRIPTOR_HUB;

    if(usb_control(d, USB_TYPE_IN | USB_TYPE_CLASS, USB_REQUEST_GET_DESCRIPTOR, (uint16_t)(type << 8), 0, descriptor,
                   sizeof(descriptor)) < 7)
    {
        kfree(h);
        return false;
    }

    d->hub           = true;
    d->hub_ports     = descriptor[2] < USB_MAX_CHILDREN ? descriptor[2] : USB_MAX_CHILDREN;
    d->tt_think_time = (uint8_t)(descriptor[3] >> 5 & 3);

    // A hub with a transaction translator a port (protocol 2) uses them only once its interface's alternate setting 1
    // is selected; until then it has a single one, which the controller must be told, as it schedules the splits of
    // full and low speed devices by their translator. Linux selects it the same way.
    d->multi_tt = d->speed == USB_SPEED_HIGH && d->descriptor.device_protocol == 2 &&
                  usb_control(d, USB_TYPE_INTERFACE, USB_REQUEST_SET_INTERFACE, 1, interface->number, NULL, 0) >= 0;

    if(!d->host->ops->set_hub(d))
    {
        kfree(h);
        return false;
    }

    if(h->super) usb_control(d, USB_TYPE_CLASS, HUB_SET_DEPTH, d->depth, 0, NULL, 0);

    klog("usb", "%s: hub, %u ports%s", d->name, d->hub_ports,
         d->speed != USB_SPEED_HIGH           ? ""
         : d->multi_tt                        ? ", a transaction translator a port"
         : d->descriptor.device_protocol == 2 ? ", one transaction translator: the hub refused one a port"
                                              : ", one transaction translator");

    for(uint8_t port = 1; port <= d->hub_ports; port++)
        usb_control(d, TYPE_PORT_OUT, HUB_SET_FEATURE, PORT_POWER, port, NULL, 0);

    timer_sleep(descriptor[5] * 2u + 20);

    for(int i = 0; i < 8; i++)
        if(!d->drivers[i])
        {
            d->drivers[i] = &h->instance;
            break;
        }

    // What is plugged in already, then the changes as they come.
    h->pending = (2U << d->hub_ports) - 2;
    hub_work(h);

    usb_endpoint endpoint = interface->endpoints[0];

    if(usb_configure_endpoint(d, &endpoint)) usb_listen(d, h->endpoint, (uint16_t)((d->hub_ports + 8) / 8), changed, h);

    return true;
}

void usb_hub_clear_tt(usb_device *d)
{
    usb_device *hub = d->tt_hub;

    if(!hub || hub->gone || d->gone) return;

    // CLEAR_TT_BUFFER (USB 2.0, 11.24.2.3) for endpoint 0: its type, control, is 0, and both directions, as a control
    // transfer moves both ways. The translator is the port's on a hub with one a port, the hub's only one otherwise.
    uint8_t  address = d->bus_address ? d->bus_address : d->address;
    uint16_t value   = (uint16_t)(address << 4);
    uint16_t tt      = hub->multi_tt ? d->tt_port : 1;

    usb_control_timeout(hub, TYPE_PORT_OUT, HUB_CLEAR_TT, value | 0x8000, tt, NULL, 0, HUB_CLEAR_TT_TIMEOUT);
    usb_control_timeout(hub, TYPE_PORT_OUT, HUB_CLEAR_TT, value, tt, NULL, 0, HUB_CLEAR_TT_TIMEOUT);
}