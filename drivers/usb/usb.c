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
 * @file usb.c
 * @brief The USB core: enumeration, class drivers, and transfers through each device's host controller.
 */

#include <base/format.h>
#include <base/string.h>

#include "arch/cpu.h"
#include "core.h"
#include "core/log.h"
#include "dev/timer.h"
#include "mm/kheap.h"

int usb_control_timeout(usb_device *d, uint8_t request_type, uint8_t request, uint16_t value, uint16_t index,
                        void *data, uint16_t length, uint32_t timeout)
{
    usb_setup setup = {request_type, request, value, index, length};

    if(d->gone) return -1;

    int moved = d->host->ops->control(d, &setup, data, timeout);

    // A failed or timed-out request of a device behind a transaction translator: its buffer is freed for the next.
    if(moved < 0 && d->tt_hub) usb_hub_clear_tt(d);

    return moved;
}

int usb_control(usb_device *d, uint8_t request_type, uint8_t request, uint16_t value, uint16_t index, void *data,
                uint16_t length)
{ return usb_control_timeout(d, request_type, request, value, index, data, length, USB_CONTROL_TIMEOUT); }

bool usb_configure_endpoint(usb_device *d, const usb_endpoint *endpoint)
{ return !d->gone && d->host->ops->configure_endpoint(d, endpoint); }

uint16_t usb_streams(usb_device *d, uint8_t endpoint)
{ return d->gone || !d->host->ops->streams ? 0 : d->host->ops->streams(d, endpoint); }

int usb_transfer(usb_device *d, uint8_t endpoint, void *data, uint32_t length, uint32_t timeout)
{ return d->gone ? -1 : d->host->ops->transfer(d, endpoint, data, length, timeout); }

int usb_transfers(usb_device *d, usb_bulk *list, unsigned count, uint32_t timeout)
{
    if(d->gone || !d->host->ops->transfers || !count)
    {
        for(unsigned i = 0; i < count; i++) list[i].moved = -1;

        return -1;
    }

    return d->host->ops->transfers(d, list, count, timeout);
}

bool usb_iso_start(usb_device *d, const usb_iso_stream *stream)
{
    if(d->gone || !d->host->ops->iso_start || !stream->callback || !stream->packets ||
       stream->packets > USB_ISO_PACKETS_MAX || !stream->packet_size)
        return false;

    return d->host->ops->iso_start(d, stream);
}

void usb_iso_stop(usb_device *d, uint8_t endpoint)
{
    if(d->host->ops->iso_stop) d->host->ops->iso_stop(d, endpoint);
}

bool usb_clear_halt(usb_device *d, uint8_t endpoint) { return !d->gone && d->host->ops->clear_halt(d, endpoint); }

bool usb_listen(usb_device *d, uint8_t endpoint, uint16_t length, usb_report_callback callback, void *context)
{ return !d->gone && d->host->ops->listen(d, endpoint, length, callback, context); }

static const char *class_name(uint8_t c)
{
    switch(c)
    {
        case USB_CLASS_HID:
            return "HID";
        case USB_CLASS_STORAGE:
            return "storage";
        case USB_CLASS_HUB:
            return "hub";
        default:
            return "other";
    }
}

void usb_attach(usb_device *d)
{
    usb_interface interface;

    for(unsigned i = 0; usb_config_interface(d->config, d->config_length, i, &interface); i++)
    {
        bool taken = usb_hub_probe(d, &interface) || usb_hid_probe(d, &interface) || usb_xbox_probe(d, &interface) ||
                     usb_storage_probe(d, &interface) || usb_bluetooth_probe(d, &interface) ||
                     usb_loadable_probe(d, i, &interface);

        if(!taken)
            klog("usb", "%s: interface %u, class %02x/%02x/%02x, has no driver", d->name, interface.number,
                 interface.interface_class, interface.subclass, interface.protocol);
    }
}

static const char *speed_name(uint8_t speed)
{
    static const char *const speeds[] = {"?", "full", "low", "high", "super", "super+"};

    return speeds[speed < 6 ? speed : 0];
}

/** The descriptor of @p type and @p index, @p length bytes of it at most; the bytes read, or -1. */
static int get_descriptor(usb_device *d, uint8_t type, uint8_t index, void *out, uint16_t length)
{ return usb_control(d, USB_TYPE_IN, USB_REQUEST_GET_DESCRIPTOR, (uint16_t)(type << 8 | index), 0, out, length); }

/**
 * How a device's configuration ranks (D138): 2 with Apple's USB Ethernet interface (FF/FD/01), which an iPhone shows
 * in a later configuration only, as usbmuxd chooses it on Linux; 0 with an RNDIS interface (02/02/FF, E0/01/03 or
 * EF/04/01), which the standard CDC classes do the same as, as Linux chooses; 1 otherwise.
 */
static int config_rank(const uint8_t *config, size_t length)
{
    usb_interface u;
    int           rank = 1;

    for(unsigned i = 0; usb_config_interface(config, length, i, &u); i++)
    {
        if(u.interface_class == 0xFF && u.subclass == 0xFD && u.protocol == 0x01) return 2;

        if((u.interface_class == 0x02 && u.subclass == 0x02 && u.protocol == 0xFF) ||
           (u.interface_class == 0xE0 && u.subclass == 0x01 && u.protocol == 0x03) ||
           (u.interface_class == 0xEF && u.subclass == 0x04 && u.protocol == 0x01))
            rank = 0;
    }

    return rank;
}

/// The devices attached, for DOS64_SYS_USB_DEVICE (D174).

#define REGISTERED 128

static usb_device *registered[REGISTERED];

static void usb_register(usb_device *d)
{
    for(int i = 0; i < REGISTERED; i++)
        if(!registered[i])
        {
            registered[i] = d;
            return;
        }
}

static void usb_unregister(usb_device *d)
{
    for(int i = 0; i < REGISTERED; i++)
        if(registered[i] == d) registered[i] = NULL;
}

bool usb_describe(uint32_t index, dos64_usb_device_info *info)
{
    uint64_t    flags = cpu_save_flags_and_disable();
    usb_device *d     = NULL;

    for(int i = 0; i < REGISTERED && !d; i++)
        if(registered[i] && !registered[i]->gone && index-- == 0) d = registered[i];

    if(d)
    {
        base_memset(info, 0, sizeof(*info));
        info->vendor_id    = d->descriptor.vendor;
        info->product_id   = d->descriptor.product;
        info->release      = d->descriptor.release;
        info->device_class = d->descriptor.device_class;
        info->subclass     = d->descriptor.device_subclass;
        info->protocol     = d->descriptor.device_protocol;
        info->speed        = d->speed == USB_SPEED_LOW    ? 1
                             : d->speed == USB_SPEED_FULL ? 2
                             : d->speed == USB_SPEED_HIGH ? 3
                                                          : 4;

        for(int i = 0; i < 8; i++)
            if(d->drivers[i]) info->claimed = 1;

        usb_interface u;

        for(unsigned i = 0;
            info->interface_count < DOS64_USB_INTERFACES && usb_config_interface(d->config, d->config_length, i, &u);
            i++)
        {
            info->interfaces[info->interface_count].number          = u.number;
            info->interfaces[info->interface_count].interface_class = u.interface_class;
            info->interfaces[info->interface_count].subclass        = u.subclass;
            info->interfaces[info->interface_count].protocol        = u.protocol;
            info->interface_count++;
        }

        base_strlcpy(info->location, d->name, sizeof(info->location));
    }

    cpu_restore_flags(flags);
    return d != NULL;
}

usb_device *usb_enumerate(usb_host *host, usb_device *parent, uint8_t port, uint8_t speed)
{
    usb_device *d = kzalloc(sizeof(*d));

    if(!d) return NULL;

    d->host        = host;
    d->speed       = speed;
    d->parent      = parent;
    d->parent_port = port;

    if(parent)
    {
        d->root_port = parent->root_port;
        d->depth     = (uint8_t)(parent->depth + 1);
        d->route     = parent->route | (uint32_t)(port & 15) << (4 * parent->depth);

        // Full and low speed devices behind a high speed hub go through its transaction translator.
        if(speed == USB_SPEED_FULL || speed == USB_SPEED_LOW)
        {
            d->tt_hub  = parent->speed == USB_SPEED_HIGH ? parent : parent->tt_hub;
            d->tt_port = parent->speed == USB_SPEED_HIGH ? port : parent->tt_port;
        }

        base_snprintf(d->name, sizeof(d->name), "%s.%u", parent->name, port);
    }
    else
    {
        d->root_port = port;
        base_snprintf(d->name, sizeof(d->name), "%s:%u", host->name, port);
    }

    if(!host->ops->add_device(d))
    {
        kfree(d);
        return NULL;
    }

    // The address's recovery time, 2 ms by the specification and 10 as Linux gives it. Then endpoint 0's packet size,
    // tried a few times as Linux does, and the whole device descriptor.
    const char *step = "first 8 bytes of the device descriptor";
    int         got  = -1;

    timer_sleep(10);

    for(int attempt = 0; attempt < 3 && got < 8; attempt++)
    {
        if(attempt) timer_sleep(10);

        got = get_descriptor(d, USB_DESCRIPTOR_DEVICE, 0, &d->descriptor, 8);
    }

    if(got < 8) goto fail;

    if(!usb_speed_super(speed) && d->descriptor.max_packet0 &&
       !host->ops->set_max_packet0(d, d->descriptor.max_packet0))
    {
        step = "endpoint 0's packet size";
        goto fail;
    }

    step = "device descriptor";

    if((got = get_descriptor(d, USB_DESCRIPTOR_DEVICE, 0, &d->descriptor, sizeof(d->descriptor))) <
       (int)sizeof(d->descriptor))
        goto fail;

    // A device with several configurations: the first of the best rank (config_rank), else the first.
    usb_config_descriptor config;
    unsigned              count = d->descriptor.configurations ? d->descriptor.configurations : 1;

    for(unsigned index = 0; index < count && index < 8; index++)
    {
        usb_config_descriptor header;
        uint8_t              *whole;

        step = "configuration descriptor";

        if((got = get_descriptor(d, USB_DESCRIPTOR_CONFIGURATION, (uint8_t)index, &header, sizeof(header))) <
           (int)sizeof(header))
            goto fail;

        step = "whole configuration";

        if(!(whole = kmalloc(header.total_length)) ||
           (got = get_descriptor(d, USB_DESCRIPTOR_CONFIGURATION, (uint8_t)index, whole, header.total_length)) <
               (int)header.total_length)
        {
            kfree(whole);
            goto fail;
        }

        if(!d->config || config_rank(whole, header.total_length) > config_rank(d->config, d->config_length))
        {
            kfree(d->config);
            d->config        = whole;
            d->config_length = header.total_length;
            config           = header;
        }
        else
            kfree(whole);
    }

    step = "SET_CONFIGURATION";

    if((got = usb_control(d, 0, USB_REQUEST_SET_CONFIGURATION, config.value, 0, NULL, 0)) < 0) goto fail;

    klog("usb", "%s: %04x:%04x, %s speed, class %s", d->name, d->descriptor.vendor, d->descriptor.product,
         speed_name(speed), class_name(d->descriptor.device_class ? d->descriptor.device_class : d->config[9 + 5]));

    usb_register(d);
    usb_attach(d);
    return d;

fail:
    // got: the bytes moved, -1 for an error (a stall or a transaction error), -2 for a timeout.
    klog("usb", "%s: %s speed, does not answer: %s (%d)", d->name, speed_name(speed), step, got);
    host->ops->remove_device(d);
    kfree(d->config);
    kfree(d);
    return NULL;
}

void usb_remove(usb_device *d)
{
    d->gone = true;
    usb_unregister(d);

    for(int i = 0; i <= USB_MAX_CHILDREN; i++)
        if(d->children[i])
        {
            usb_remove(d->children[i]);
            d->children[i] = NULL;
        }

    for(int i = 0; i < 8; i++)
        if(d->drivers[i] && d->drivers[i]->detach) d->drivers[i]->detach(d->drivers[i]);

    usb_loadable_forget(d);

    d->host->ops->remove_device(d);
    kfree(d->config);
    kfree(d);
}

bool usb_port_may_try(const usb_port_retry *retry)
{ return retry->failures < USB_ENUMERATE_ATTEMPTS || timer_ticks() >= retry->retry_at; }

void usb_port_tried(usb_port_retry *retry, bool worked, const char *name)
{
    if(worked)
    {
        retry->failures = 0;
        return;
    }

    if(retry->failures < USB_ENUMERATE_ATTEMPTS && ++retry->failures == USB_ENUMERATE_ATTEMPTS)
        klog("usb", "%s: the device does not work; it is tried again every %u seconds", name,
             USB_RETRY_INTERVAL / 1000);

    if(retry->failures == USB_ENUMERATE_ATTEMPTS) retry->retry_at = timer_ticks() + USB_RETRY_INTERVAL;
}