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
 * @file loadable.c
 * @brief USB devices for loadable drivers (driver ABI 6, D138).
 *
 * A loadable driver registers with dos64k_usb_register() and is offered every interface the kernel's own class
 * drivers did not take: those the kernel set aside before it registered, and each one of a device plugged in later.
 * Taking an interface of a device gives the driver an instance in the device's list, so that its disconnect is called
 * when the device goes away. The transfers are the USB core's own.
 */

#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>

#include "core.h"
#include "core/log.h"
#include "mm/kheap.h"

#define DRIVERS_MAX 8
#define PENDING_MAX 32

/** A driver's hold on a device: what the device's list keeps, so that the driver hears of its going. */
typedef struct
{
    usb_driver_instance     base;
    const dos64_usb_driver *driver;
    usb_device             *device;
} instance;

static const dos64_usb_driver *drivers[DRIVERS_MAX];

/// Interfaces no driver took, by their device and their index in its configuration.
static struct
{
    usb_device *device;
    unsigned    index;
} pending[PENDING_MAX];

static void detach(usb_driver_instance *base)
{
    instance *i = (instance *)base;

    if(i->driver->disconnect) i->driver->disconnect(i->driver->context, (dos64_usb_device *)i->device);

    kfree(i);
}

/** Notes that @p driver holds @p d, once: false when the device's list is full. */
static bool hold(const dos64_usb_driver *driver, usb_device *d)
{
    int free_slot = -1;

    for(int s = 0; s < 8; s++)
    {
        if(d->drivers[s] && d->drivers[s]->detach == detach && ((instance *)d->drivers[s])->driver == driver)
            return true;

        if(!d->drivers[s] && free_slot < 0) free_slot = s;
    }

    if(free_slot < 0) return false;

    instance *i = kzalloc(sizeof(*i));

    if(!i) return false;

    *i                    = (instance){{detach}, driver, d};
    d->drivers[free_slot] = &i->base;
    return true;
}

/** Offers interface @p u of @p d to @p driver: true when it took it. */
static bool offer(const dos64_usb_driver *driver, usb_device *d, const usb_interface *u)
{
    dos64_usb_interface info = {
        .name            = d->name,
        .vendor          = d->descriptor.vendor,
        .product         = d->descriptor.product,
        .number          = u->number,
        .interface_class = u->interface_class,
        .subclass        = u->subclass,
        .protocol        = u->protocol,
        .endpoint_count  = u->endpoint_count,
        .config          = d->config,
        .config_length   = d->config_length,
    };

    for(unsigned e = 0; e < u->endpoint_count && e < 8; e++)
        info.endpoints[e] = (dos64_usb_endpoint){u->endpoints[e].address, u->endpoints[e].type,
                                                 u->endpoints[e].max_packet, u->endpoints[e].interval};

    if(!driver->probe || !driver->probe(driver->context, (dos64_usb_device *)d, &info)) return false;

    if(!hold(driver, d)) klog("usb", "%s: no room to note %s's hold on it", d->name, driver->name);

    return true;
}

bool usb_loadable_probe(usb_device *d, unsigned index, const usb_interface *u)
{
    for(int i = 0; i < DRIVERS_MAX; i++)
        if(drivers[i] && offer(drivers[i], d, u)) return true;

    // Kept for a driver that registers later.
    for(int i = 0; i < PENDING_MAX; i++)
        if(!pending[i].device)
        {
            pending[i].device = d;
            pending[i].index  = index;
            break;
        }

    return false;
}

void usb_loadable_forget(usb_device *d)
{
    for(int i = 0; i < PENDING_MAX; i++)
        if(pending[i].device == d) pending[i].device = NULL;
}

DOS64_KERNEL_API int dos64k_usb_register(const dos64_usb_driver *driver)
{
    int slot = -1;

    for(int i = 0; i < DRIVERS_MAX && slot < 0; i++)
        if(!drivers[i]) slot = i;

    if(!driver || slot < 0) return -DOS64_E_NOT_READY;

    drivers[slot] = driver;

    // The interfaces set aside so far, in the order they came.
    for(int i = 0; i < PENDING_MAX; i++)
    {
        usb_device   *d = pending[i].device;
        usb_interface u;

        if(!d || d->gone || !usb_config_interface(d->config, d->config_length, pending[i].index, &u)) continue;

        if(offer(driver, d, &u)) pending[i].device = NULL;
    }

    return 0;
}

DOS64_KERNEL_API void dos64k_usb_unregister(const dos64_usb_driver *driver)
{
    for(int i = 0; i < DRIVERS_MAX; i++)
        if(drivers[i] == driver) drivers[i] = NULL;
}

DOS64_KERNEL_API int dos64k_usb_control(dos64_usb_device *device, uint8_t request_type, uint8_t request, uint16_t value,
                                        uint16_t index, void *data, uint16_t length)
{
    usb_device *d = (usb_device *)device;

    return d->gone ? -1 : usb_control(d, request_type, request, value, index, data, length);
}

DOS64_KERNEL_API bool dos64k_usb_configure_endpoint(dos64_usb_device *device, const dos64_usb_endpoint *endpoint)
{
    usb_device  *d = (usb_device *)device;
    usb_endpoint e = {endpoint->address, endpoint->type, endpoint->max_packet, endpoint->interval, 0};

    return !d->gone && usb_configure_endpoint(d, &e);
}

DOS64_KERNEL_API int dos64k_usb_transfer(dos64_usb_device *device, uint8_t endpoint, void *data, uint32_t length,
                                         uint32_t timeout)
{
    usb_device *d = (usb_device *)device;

    return d->gone ? -1 : usb_transfer(d, endpoint, data, length, timeout);
}

DOS64_KERNEL_API bool dos64k_usb_listen(dos64_usb_device *device, uint8_t endpoint, uint16_t length,
                                        dos64_usb_callback callback, void *context)
{
    usb_device *d = (usb_device *)device;

    return !d->gone && usb_listen(d, endpoint, length, callback, context);
}