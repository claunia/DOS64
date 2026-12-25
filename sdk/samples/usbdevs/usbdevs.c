// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file usbdevs.c
 * @brief The USB devices attached, hubs included: each with its vendor and product IDs, its class and its interfaces'
 * classes, its speed, whether a driver has it, and the hub it hangs from, found by its place on the bus.
 *
 * USBDEVS lists them; USBDEVS /W lists them again each time one comes or goes, until a key is pressed.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>

#define MAX_DEVICES 64  ///< Devices the program keeps.

/** A class's name, from the USB-IF's base class codes. */
static const char *class_name(uint8_t code)
{
    switch(code)
    {
        case 0x00:
            return "by interface";
        case 0x01:
            return "audio";
        case 0x02:
            return "communications";
        case 0x03:
            return "HID";
        case 0x05:
            return "physical";
        case 0x06:
            return "image";
        case 0x07:
            return "printer";
        case 0x08:
            return "mass storage";
        case 0x09:
            return "hub";
        case 0x0A:
            return "CDC data";
        case 0x0B:
            return "smart card";
        case 0x0E:
            return "video";
        case 0x0F:
            return "health";
        case 0x10:
            return "audio/video";
        case 0xDC:
            return "diagnostic";
        case 0xE0:
            return "wireless";
        case 0xEF:
            return "miscellaneous";
        case 0xFE:
            return "application";
        case 0xFF:
            return "vendor's own";
        default:
            return "other";
    }
}

/** Reads every device attached now into @p devices; returns how many. */
static unsigned read_devices(dos64_usb_device_info *devices)
{
    unsigned count = 0;

    while(count < MAX_DEVICES)
    {
        memset(&devices[count], 0, sizeof(devices[count]));

        if(dos64_get_usb_device(count, &devices[count]) < 0) break;

        count++;
    }

    return count;
}

/**
 * The hub device @p d hangs from. Its location is its controller and the ports from the root hub down, as
 * "usb3:1.2": the hub is the device at "usb3:1", and a device on a port of the root hub itself, as "usb3:1", hangs from
 * the controller's root hub, which is no device of the list.
 */
static void show_hub(const dos64_usb_device_info *devices, unsigned count, const dos64_usb_device_info *d)
{
    char        parent[sizeof(d->location)];
    const char *dot = strrchr(d->location, '.');

    if(!dot)
    {
        const char *colon = strchr(d->location, ':');

        printf("  On the root hub of %.*s\n", colon ? (int)(colon - d->location) : (int)strlen(d->location),
               d->location);
        return;
    }

    snprintf(parent, sizeof(parent), "%.*s", (int)(dot - d->location), d->location);

    for(unsigned i = 0; i < count; i++)
        if(!strcmp(devices[i].location, parent))
        {
            printf("  On port %s of the hub at %s, %04X:%04X\n", dot + 1, parent, devices[i].vendor_id,
                   devices[i].product_id);
            return;
        }

    printf("  On port %s of the hub at %s\n", dot + 1, parent);
}

static void list(const dos64_usb_device_info *devices, unsigned count)
{
    static const char *const speeds[] = {"?", "low speed", "full speed", "high speed", "super speed"};

    if(!count) printf("There is no USB device.\n");

    for(unsigned i = 0; i < count; i++)
    {
        const dos64_usb_device_info *d = &devices[i];

        printf("%-12s %04X:%04X, release %X.%02X, %s, class %02X (%s)%s\n", d->location, d->vendor_id, d->product_id,
               d->release >> 8, d->release & 0xFF, d->speed < 5 ? speeds[d->speed] : "?", d->device_class,
               class_name(d->device_class), d->claimed ? ", driven" : "");
        show_hub(devices, count, d);

        for(unsigned n = 0; n < d->interface_count && n < DOS64_USB_INTERFACES; n++)
            printf("  Interface %u: class %02X (%s), subclass %02X, protocol %02X\n", d->interfaces[n].number,
                   d->interfaces[n].interface_class, class_name(d->interfaces[n].interface_class),
                   d->interfaces[n].subclass, d->interfaces[n].protocol);
    }
}

int main(int argc, char **argv)
{
    static dos64_usb_device_info devices[MAX_DEVICES], last[MAX_DEVICES];
    unsigned                     count = read_devices(devices);

    list(devices, count);

    if(argc < 2 || (argv[1][0] != '/' && argv[1][0] != '-') || (argv[1][1] != 'W' && argv[1][1] != 'w')) return 0;

    printf("Watching for devices that come and go; press a key to end.\n");

    // There is no event for a device that comes or goes: the list is read again each half second and compared.
    while(!dos64_console_status())
    {
        unsigned before = count;

        memcpy(last, devices, sizeof(devices));
        dos64_sleep(500);
        count = read_devices(devices);

        if(count == before && !memcmp(last, devices, count * sizeof(devices[0]))) continue;

        dos64_time now;

        dos64_get_time(&now);
        printf("\nAt %02u:%02u:%02u, %u devices:\n", now.hour, now.minute, now.second, count);
        list(devices, count);
    }

    dos64_console_read(0);

    return 0;
}