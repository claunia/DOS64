// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file btdevs.c
 * @brief The Bluetooth controllers, and the devices each heard and those paired with it: each device's address, name,
 * kind, signal, battery level, and whether it is paired, connected and encrypted.
 *
 * BTDEVS lists what the controllers know; BTDEVS /S[:seconds] scans first, for 10 seconds unless told, for the
 * devices in range. A paired device's battery level is the last it told: the program says when it is not connected.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

/** A kind of device's name, by DOS64_BLUETOOTH_KIND_*. */
static const char *kind_name(unsigned kind)
{
    static const char *const names[] = {
        "unknown", "computer", "phone",  "headset", "speaker", "keyboard", "mouse",   "keyboard and mouse",
        "gamepad", "tablet",   "remote", "input",   "display", "watch",    "printer", "network",
        "health",  "toy",      "tag",    "other"};

    return kind < sizeof(names) / sizeof(names[0]) ? names[kind] : "unknown";
}

/** Lists the devices controller @p index knows. */
static void list_devices(unsigned index)
{
    static dos64_bluetooth_device devices[DOS64_BLUETOOTH_DEVICES_MAX + DOS64_BLUETOOTH_PAIRED_MAX];
    int64_t                       count = dos64_bluetooth_devices(index, devices, sizeof(devices) / sizeof(devices[0]));

    if(count <= 0)
    {
        printf("  No devices heard or paired.\n");
        return;
    }

    for(int64_t i = 0; i < count && i < (int64_t)(sizeof(devices) / sizeof(devices[0])); i++)
    {
        const dos64_bluetooth_device *d = &devices[i];

        printf("  %02X:%02X:%02X:%02X:%02X:%02X %-20s %s%s%s%s%s\n", d->address[0], d->address[1], d->address[2],
               d->address[3], d->address[4], d->address[5], d->name[0] ? d->name : "(no name)", kind_name(d->kind),
               d->flags & DOS64_BLUETOOTH_DEVICE_LE ? ", LE" : "",
               d->flags & DOS64_BLUETOOTH_DEVICE_PAIRED ? ", paired" : "",
               d->flags & DOS64_BLUETOOTH_DEVICE_CONNECTED ? ", connected" : "",
               d->flags & DOS64_BLUETOOTH_DEVICE_ENCRYPTED ? ", encrypted" : "");

        // The battery's level holds only when the device told one, since DOS64 started; one that is not connected
        // now told it before it went.
        if(d->flags & DOS64_BLUETOOTH_DEVICE_BATTERY)
            printf("    Battery at %u%%%s\n", d->battery,
                   d->flags & DOS64_BLUETOOTH_DEVICE_CONNECTED ? "" : ", when it was last connected");

        // The signal and the age hold only for a device heard since the controller was turned on.
        if(d->flags & DOS64_BLUETOOTH_DEVICE_HEARD)
        {
            if(d->signal != DOS64_BLUETOOTH_NO_SIGNAL)
                printf("    Heard %u seconds ago, at %d dBm\n", d->age, d->signal);
            else
                printf("    Heard %u seconds ago\n", d->age);
        }
    }
}

int main(int argc, char **argv)
{
    static const char *const states[] = {"off", "starting", "on", "failed"};

    unsigned scan = 0;

    if(argc > 1 && (argv[1][0] == '/' || argv[1][0] == '-') && (argv[1][1] == 'S' || argv[1][1] == 's'))
        scan = argv[1][2] == ':' ? (unsigned)atoi(argv[1] + 3) : DOS64_BLUETOOTH_SCAN_SECONDS;

    unsigned index;

    for(index = 0;; index++)
    {
        dos64_bluetooth_controller c;

        memset(&c, 0, sizeof(c));
        c.size = sizeof(c);

        if(dos64_bluetooth_controller_info(index, &c) < 0) break;

        printf("%s: %02X:%02X:%02X:%02X:%02X:%02X, %s, %04X:%04X, %s%s%s\n", c.name, c.address[0], c.address[1],
               c.address[2], c.address[3], c.address[4], c.address[5], c.device, c.vendor, c.product,
               c.state < 4 ? states[c.state] : "?", c.flags & DOS64_BLUETOOTH_BREDR ? ", BR/EDR" : "",
               c.flags & DOS64_BLUETOOTH_LE ? ", LE" : "");

        // A scan runs while the program waits: it asks each second whether it still does.
        if(scan && c.state == DOS64_BLUETOOTH_ON && dos64_bluetooth_scan(index, scan) >= 0)
        {
            printf("  Scanning for %u seconds...\n", scan);

            while(dos64_bluetooth_scanning(index) == 1) dos64_sleep(1000);
        }

        list_devices(index);
    }

    if(!index) printf("There is no Bluetooth controller.\n");

    return 0;
}