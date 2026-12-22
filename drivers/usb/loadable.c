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
 *
 * Each listen, and each isochronous stream, goes through a record of its own, which says whose it is: the driver's
 * callback is reached only through it, so that a driver that unregisters, or a device that goes away, is called no
 * more. A driver that unregisters is
 * told of each device it holds as if it went away, and the interfaces it took are offered to the other drivers again.
 */

#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>

#include "arch/cpu.h"
#include "core.h"
#include "core/log.h"
#include "mm/kheap.h"

#define DRIVERS_MAX 8
#define PENDING_MAX 32
#define LISTENS_MAX 32
#define STREAMS_MAX 16

/** A driver's hold on a device: what the device's list keeps, so that the driver hears of its going. */
typedef struct instance
{
    usb_driver_instance     base;
    const dos64_usb_driver *driver;
    usb_device             *device;
    uint32_t                interfaces;  ///< The interfaces it took, by their index in the configuration, a bit each.
    struct instance        *next;        ///< Every instance, so that a driver that unregisters finds its own.
} instance;

/** A loadable driver's listen. */
typedef struct
{
    usb_device                 *device;  ///< NULL when the record is free.
    const dos64_usb_driver     *driver;  ///< Whose it is; NULL once it no longer listens for one.
    uint8_t                     endpoint;
    volatile dos64_usb_callback callback;  ///< NULL once the driver is not to be called any more.
    void                       *context;
} listening;

/** A loadable driver's isochronous stream (D347). */
typedef struct
{
    usb_device                     *device;  ///< NULL when the record is free.
    const dos64_usb_driver         *driver;
    uint8_t                         endpoint;
    volatile dos64_usb_iso_callback callback;  ///< NULL once the driver is not to be called any more.
    void                           *context;
} streaming;

static const dos64_usb_driver *drivers[DRIVERS_MAX];
static instance               *instances;
static listening               listens[LISTENS_MAX];
static streaming               streams[STREAMS_MAX];

/// The driver whose probe is running, and the device it looks at: its listens are its own before it holds the device.
static const dos64_usb_driver *probing_driver;
static usb_device             *probing_device;

/// Interfaces no driver took, by their device and their index in its configuration.
static struct
{
    usb_device *device;
    unsigned    index;
} pending[PENDING_MAX];

/** What a listened endpoint gave, in the interrupt: to its driver, while it is there. */
static void report(void *context, const uint8_t *data, uint32_t length)
{
    listening         *l        = context;
    dos64_usb_callback callback = l->callback;

    if(callback) callback(l->context, data, length);
}

/** A packet of a stream, in the interrupt: to its driver, while it is there. */
static void packet_done(void *context, usb_iso_packet *packet)
{
    streaming             *s        = context;
    dos64_usb_iso_callback callback = s->callback;

    if(callback) callback(s->context, (dos64_usb_iso_packet *)packet);
}

/**
 * Stops the streams of @p driver, or of any driver when NULL, on @p device, or on every device when NULL, and frees
 * their records.
 */
static void stop_streams(const dos64_usb_driver *driver, const usb_device *device)
{
    for(int i = 0; i < STREAMS_MAX; i++)
    {
        streaming  *s = &streams[i];
        usb_device *d = s->device;

        if(!d || (driver && s->driver != driver) || (device && d != device)) continue;

        uint64_t flags = cpu_save_flags_and_disable();

        usb_iso_stop(d, s->endpoint);
        s->callback = NULL;
        s->driver   = NULL;
        s->device   = NULL;
        cpu_restore_flags(flags);
    }
}

/**
 * Stops the listens of @p driver on @p device, or on every device when NULL: its callback is called no more. The
 * controller stops listening when it can; when it cannot, or the device is going away, the record stays taken until
 * the device goes, as the controller still has it. Its streams stop too.
 */
static void stop_listens(const dos64_usb_driver *driver, const usb_device *device)
{
    stop_streams(driver, device);

    for(int i = 0; i < LISTENS_MAX; i++)
    {
        listening  *l = &listens[i];
        usb_device *d = l->device;

        if(!d || l->driver != driver || (device && d != device)) continue;

        uint64_t flags = cpu_save_flags_and_disable();

        l->callback = NULL;
        l->driver   = NULL;
        cpu_restore_flags(flags);

        if(!d->gone && d->host->ops->unlisten)
        {
            d->host->ops->unlisten(d, l->endpoint);
            l->device = NULL;
        }
    }
}

/** Takes @p i out of the list of instances. */
static void unlink_instance(instance *i)
{
    for(instance **p = &instances; *p; p = &(*p)->next)
        if(*p == i)
        {
            *p = i->next;
            break;
        }
}

static void detach(usb_driver_instance *base)
{
    instance *i = (instance *)base;

    // Its reports stop before the driver frees what they go to.
    stop_listens(i->driver, i->device);

    if(i->driver->disconnect) i->driver->disconnect(i->driver->context, (dos64_usb_device *)i->device);

    unlink_instance(i);
    kfree(i);
}

/** The instance by which @p driver holds @p d, or NULL. */
static instance *holding(const dos64_usb_driver *driver, const usb_device *d)
{
    for(unsigned s = 0; s < sizeof(d->drivers) / sizeof(d->drivers[0]); s++)
        if(d->drivers[s] && d->drivers[s]->detach == detach && ((instance *)d->drivers[s])->driver == driver)
            return (instance *)d->drivers[s];

    return NULL;
}

/**
 * Offers interface @p u, the @p index th of @p d, to @p driver: true when it took it. A driver that does not hold the
 * device yet is offered it only when the device's list has room for its instance, which is set aside before the probe,
 * so that a driver that takes an interface always hears of its device's going.
 */
static bool offer(const dos64_usb_driver *driver, usb_device *d, unsigned index, const usb_interface *u)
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

    if(!driver->probe) return false;

    instance *held = holding(driver, d), *added = NULL;
    int       slot = -1;

    if(!held)
    {
        for(unsigned s = 0; s < sizeof(d->drivers) / sizeof(d->drivers[0]) && slot < 0; s++)
            if(!d->drivers[s]) slot = (int)s;

        if(slot < 0 || !(added = kzalloc(sizeof(*added))))
        {
            klog("usb", "%s: no room for %s to take interface %u", d->name, driver->name, u->number);
            return false;
        }

        *added           = (instance){{detach}, driver, d, 0, NULL};
        d->drivers[slot] = &added->base;
    }

    const dos64_usb_driver *outer_driver = probing_driver;
    usb_device             *outer_device = probing_device;

    probing_driver = driver;
    probing_device = d;

    bool taken = driver->probe(driver->context, (dos64_usb_device *)d, &info);

    probing_driver = outer_driver;
    probing_device = outer_device;

    if(!taken)
    {
        if(added)
        {
            d->drivers[slot] = NULL;
            kfree(added);
        }

        return false;
    }

    if(added)
    {
        added->next = instances;
        instances   = added;
        held        = added;
    }

    if(index < 32) held->interfaces |= 1U << index;

    return true;
}

bool usb_loadable_probe(usb_device *d, unsigned index, const usb_interface *u)
{
    for(int i = 0; i < DRIVERS_MAX; i++)
        if(drivers[i] && offer(drivers[i], d, index, u)) return true;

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

    stop_streams(NULL, d);

    // The listens its drivers' going left to it end with the device.
    for(int i = 0; i < LISTENS_MAX; i++)
        if(listens[i].device == d)
        {
            uint64_t flags = cpu_save_flags_and_disable();

            listens[i].callback = NULL;
            listens[i].driver   = NULL;
            listens[i].device   = NULL;
            cpu_restore_flags(flags);
        }
}

DOS64_KERNEL_API int dos64k_usb_register(const dos64_usb_driver *driver)
{
    int slot = -1;

    if(!driver) return -DOS64_E_INVALID_PARAMETER;

    for(int i = 0; i < DRIVERS_MAX && slot < 0; i++)
        if(!drivers[i]) slot = i;

    if(slot < 0) return -DOS64_E_TOO_MANY_OPEN;

    drivers[slot] = driver;

    // The interfaces set aside so far, in the order they came.
    for(int i = 0; i < PENDING_MAX; i++)
    {
        usb_device   *d = pending[i].device;
        usb_interface u;

        if(!d || d->gone || !usb_config_interface(d->config, d->config_length, pending[i].index, &u)) continue;

        if(offer(driver, d, pending[i].index, &u)) pending[i].device = NULL;
    }

    return 0;
}

DOS64_KERNEL_API void dos64k_usb_unregister(const dos64_usb_driver *driver)
{
    if(!driver) return;

    for(int i = 0; i < DRIVERS_MAX; i++)
        if(drivers[i] == driver) drivers[i] = NULL;

    // Each device it holds is let go of as if it went away, and the interfaces it took go to the others, or wait.
    for(;;)
    {
        instance *i = instances;

        while(i && i->driver != driver) i = i->next;

        if(!i) break;

        usb_device *d          = i->device;
        uint32_t    interfaces = i->interfaces;

        for(unsigned s = 0; s < sizeof(d->drivers) / sizeof(d->drivers[0]); s++)
            if(d->drivers[s] == &i->base) d->drivers[s] = NULL;

        detach(&i->base);

        for(unsigned index = 0; index < 32 && !d->gone; index++)
        {
            usb_interface u;

            if(interfaces >> index & 1 && usb_config_interface(d->config, d->config_length, index, &u))
                usb_loadable_probe(d, index, &u);
        }
    }

    // And the listens of devices it did not take.
    stop_listens(driver, NULL);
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

/**
 * Whose a listen on @p endpoint of @p d is: the driver whose probe looks at the device, or the loadable driver that
 * holds it; of several, the one that took the interface with the endpoint, or else the first. NULL when none holds it.
 */
static const dos64_usb_driver *owner(usb_device *d, uint8_t endpoint)
{
    const instance *first = NULL;

    if(probing_device == d) return probing_driver;

    for(unsigned s = 0; s < sizeof(d->drivers) / sizeof(d->drivers[0]); s++)
    {
        if(!d->drivers[s] || d->drivers[s]->detach != detach) continue;

        const instance *i = (const instance *)d->drivers[s];

        if(!first) first = i;

        for(unsigned index = 0; index < 32; index++)
        {
            usb_interface u;

            if(!(i->interfaces >> index & 1) || !usb_config_interface(d->config, d->config_length, index, &u)) continue;

            for(unsigned e = 0; e < u.endpoint_count && e < 8; e++)
                if(u.endpoints[e].address == endpoint) return i->driver;
        }
    }

    return first ? first->driver : NULL;
}

DOS64_KERNEL_API bool dos64k_usb_listen(dos64_usb_device *device, uint8_t endpoint, uint16_t length,
                                        dos64_usb_callback callback, void *context)
{
    usb_device             *d      = (usb_device *)device;
    const dos64_usb_driver *driver = d->gone || !callback ? NULL : owner(d, endpoint);
    listening              *l      = NULL;

    if(!driver) return false;

    for(int i = 0; i < LISTENS_MAX && !l; i++)
        if(!listens[i].device) l = &listens[i];

    if(!l)
    {
        klog("usb", "%s: no room to listen to endpoint %02x for %s", d->name, endpoint, driver->name);
        return false;
    }

    *l = (listening){d, driver, endpoint, callback, context};

    if(usb_listen(d, endpoint, length, report, l)) return true;

    l->device = NULL;
    return false;
}

DOS64_KERNEL_API uint8_t dos64k_usb_speed(dos64_usb_device *device)
{
    const usb_device *d = (const usb_device *)device;

    return d->speed == USB_SPEED_LOW ? 1 : d->speed == USB_SPEED_FULL ? 2 : d->speed == USB_SPEED_HIGH ? 3 : 4;
}

DOS64_KERNEL_API bool dos64k_usb_iso_start(dos64_usb_device *device, uint8_t endpoint, uint16_t packets,
                                           uint32_t packet_size, dos64_usb_iso_callback callback, void *context)
{
    usb_device             *d      = (usb_device *)device;
    const dos64_usb_driver *driver = d->gone || !callback ? NULL : owner(d, endpoint);
    streaming              *s      = NULL;

    if(!driver) return false;

    uint64_t flags = cpu_save_flags_and_disable();

    // A stream started again keeps its record.
    for(int i = 0; i < STREAMS_MAX && !s; i++)
        if(streams[i].device == d && streams[i].endpoint == endpoint) s = &streams[i];

    for(int i = 0; i < STREAMS_MAX && !s; i++)
        if(!streams[i].device) s = &streams[i];

    if(!s)
    {
        cpu_restore_flags(flags);
        klog("usb", "%s: no room for a stream on endpoint %02x for %s", d->name, endpoint, driver->name);
        return false;
    }

    *s = (streaming){d, driver, endpoint, callback, context};

    usb_iso_stream stream = {endpoint, packets, packet_size, packet_done, s};
    bool           ok     = usb_iso_start(d, &stream);

    if(!ok) *s = (streaming){0};

    cpu_restore_flags(flags);
    return ok;
}

DOS64_KERNEL_API void dos64k_usb_iso_stop(dos64_usb_device *device, uint8_t endpoint)
{
    usb_device *d     = (usb_device *)device;
    uint64_t    flags = cpu_save_flags_and_disable();

    usb_iso_stop(d, endpoint);

    for(int i = 0; i < STREAMS_MAX; i++)
        if(streams[i].device == d && streams[i].endpoint == endpoint) streams[i].callback = NULL;

    cpu_restore_flags(flags);
}