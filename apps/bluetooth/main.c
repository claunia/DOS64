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
 * @file main.c
 * @brief BLUETOOTH.EXE: the Bluetooth controllers, turned on and off, and the devices around them (D358, D359).
 *
 *     BLUETOOTH [ON | OFF] [/C:n]
 *     BLUETOOTH SCAN [seconds] [/C:n]
 *
 * Alone, it lists the controllers; ON and OFF turn one on and off; SCAN scans for the devices around it and lists
 * them, with their addresses, what they are, their signals and their names.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#define NAME_COLUMNS 26  ///< Characters of a name shown in the list of devices.

static void usage(void)
{
    printf("Shows the Bluetooth controllers, turns them on and off, and finds the devices\n"
           "around them.\n\n"
           "BLUETOOTH [ON | OFF] [/C:n]\n"
           "BLUETOOTH SCAN [seconds] [/C:n]\n\n"
           "  ON       Turns the controller on.\n"
           "  OFF      Turns the controller off: it finds nothing and nothing finds it.\n"
           "  SCAN     Finds the devices around the controller and lists them.\n"
           "  seconds  How long SCAN looks for each kind of device, 10 unless told,\n"
           "           60 at most.\n"
           "  /C:n     The controller, from 1, as BLUETOOTH alone lists them; 1 unless told.\n\n"
           "BLUETOOTH alone lists the controllers.\n");
}

static const char *version_name(uint8_t version)
{
    static const char *const names[] = {"1.0b", "1.1", "1.2", "2.0", "2.1", "3.0", "4.0", "4.1",
                                        "4.2",  "5.0", "5.1", "5.2", "5.3", "5.4", "6.0"};

    return version < sizeof(names) / sizeof(names[0]) ? names[version] : "?";
}

static const char *manufacturer_name(uint16_t id)
{
    switch(id)
    {
        case 2:
            return "Intel";
        case 10:
            return "CSR";
        case 13:
            return "Texas Instruments";
        case 15:
            return "Broadcom";
        case 29:
            return "Qualcomm";
        case 70:
            return "MediaTek";
        case 93:
            return "Realtek";
        case 305:
            return "Cypress";
        default:
            return NULL;
    }
}

static const char *state_name(uint8_t state)
{
    switch(state)
    {
        case DOS64_BLUETOOTH_OFF:
            return "Off";
        case DOS64_BLUETOOTH_STARTING:
            return "Starting";
        case DOS64_BLUETOOTH_ON:
            return "On";
        default:
            return "Failed";
    }
}

static const char *kind_name(uint8_t kind)
{
    static const char *const names[] = {"-",       "Computer", "Phone",  "Headset", "Speaker", "Keyboard", "Mouse",
                                        "Combo",   "Gamepad",  "Tablet", "Remote",  "Input",   "Display",  "Watch",
                                        "Printer", "Network",  "Health", "Toy",     "Tag",     "Other"};

    return kind < sizeof(names) / sizeof(names[0]) ? names[kind] : "Other";
}

static void print_address(const uint8_t a[6])
{ printf("%02X:%02X:%02X:%02X:%02X:%02X", a[0], a[1], a[2], a[3], a[4], a[5]); }

/** Prints a UTF-8 name, cut to @p columns characters. */
static void print_name(const char *name, int columns)
{
    const unsigned char *p     = (const unsigned char *)name;
    size_t               bytes = 0;
    int                  shown = 0;

    while(p[bytes] && shown < columns)
    {
        bytes++;

        while((p[bytes] & 0xC0) == 0x80) bytes++;

        shown++;
    }

    printf("%.*s%s", (int)bytes, name, p[bytes] ? "..." : "");
}

static int list_controllers(void)
{
    dos64_bluetooth_controller c = {.size = sizeof(c)};

    if(dos64_bluetooth_controller_info(0, &c) < 0)
    {
        printf("No Bluetooth controller\n");
        return 1;
    }

    printf("    Name  Address            Version  Kinds       State     Made by\n");

    for(unsigned i = 0; dos64_bluetooth_controller_info(i, &c) >= 0; i++)
    {
        const char *made = manufacturer_name(c.manufacturer);
        char        kinds[16];

        snprintf(kinds, sizeof(kinds), "%s%s%s", c.flags & DOS64_BLUETOOTH_BREDR ? "BR/EDR" : "",
                 (c.flags & DOS64_BLUETOOTH_BREDR) && (c.flags & DOS64_BLUETOOTH_LE) ? ", " : "",
                 c.flags & DOS64_BLUETOOTH_LE ? "LE" : "");
        printf("%2u  %-4s  ", i + 1, c.name);
        print_address(c.address);
        printf("  %-7s  %-10s  %-8s  ",
               c.state == DOS64_BLUETOOTH_ON || c.state == DOS64_BLUETOOTH_OFF ? version_name(c.hci_version) : "-",
               kinds, state_name(c.state));

        if(made)
            printf("%s", made);
        else
            printf("#%u", c.manufacturer);

        printf(", USB %04X:%04X\n", c.vendor, c.product);
        c.size = sizeof(c);
    }

    return 0;
}

static int power(unsigned index, bool on)
{
    int64_t r = dos64_bluetooth_power(index, on);

    if(r == -DOS64_E_NO_MORE_FILES)
    {
        printf("No such Bluetooth controller\n");
        return 1;
    }

    if(r < 0)
    {
        printf("The Bluetooth controller does not answer\n");
        return 2;
    }

    printf("Bluetooth is %s\n", on ? "on" : "off");
    return 0;
}

static int scan(unsigned index, unsigned seconds)
{
    int64_t r = dos64_bluetooth_scan(index, seconds);

    if(r == -DOS64_E_NO_MORE_FILES)
    {
        printf("No such Bluetooth controller\n");
        return 1;
    }

    if(r < 0)
    {
        printf("The Bluetooth controller is off: BLUETOOTH ON turns it on\n");
        return 2;
    }

    printf("Looking for Bluetooth devices");
    fflush(stdout);

    while(dos64_bluetooth_scanning(index) > 0)
    {
        dos64_sleep(1000);
        putchar('.');
        fflush(stdout);
    }

    printf("\n\n");

    static dos64_bluetooth_device devices[DOS64_BLUETOOTH_DEVICES_MAX];
    int64_t                       n = dos64_bluetooth_devices(index, devices, DOS64_BLUETOOTH_DEVICES_MAX);

    if(n < 0)
    {
        printf("The Bluetooth controller went away\n");
        return 2;
    }

    if(!n)
    {
        printf("No Bluetooth device was found\n");
        return 0;
    }

    printf("Address            Type        Kind      Signal   Name\n");

    for(int64_t i = 0; i < n && i < DOS64_BLUETOOTH_DEVICES_MAX; i++)
    {
        const dos64_bluetooth_device *d     = &devices[i];
        bool                          bredr = d->flags & DOS64_BLUETOOTH_DEVICE_BREDR;
        bool                          le    = d->flags & DOS64_BLUETOOTH_DEVICE_LE;
        char                          signal[16];

        if(d->signal == DOS64_BLUETOOTH_NO_SIGNAL)
            strcpy(signal, "-");
        else
            snprintf(signal, sizeof(signal), "%d dBm", d->signal);

        print_address(d->address);
        printf("  %-10s  %-8s  %-7s  ",
               bredr && le                                ? "BR/EDR, LE"
               : bredr                                    ? "BR/EDR"
               : d->flags & DOS64_BLUETOOTH_DEVICE_RANDOM ? "LE random"
                                                          : "LE",
               kind_name(d->kind), signal);
        print_name(d->name[0] ? d->name : "-", NAME_COLUMNS);
        putchar('\n');
    }

    printf("\n%d Bluetooth device%s found\n", (int)n, n == 1 ? "" : "s");
    return 0;
}

int main(int argc, char **argv)
{
    enum
    {
        LIST,
        ON,
        OFF,
        SCAN
    } action = LIST;

    unsigned seconds = 0, controller = 1;
    bool     have_seconds = false;

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(!strcmp(a, "/?"))
        {
            usage();
            return 0;
        }

        if(!dos64_strnicmp(a, "/C:", 3) && isdigit((unsigned char)a[3]))
        {
            char         *end;
            unsigned long n = strtoul(a + 3, &end, 10);

            if(*end || n < 1 || n > 99)
            {
                printf("Invalid parameter - %s\n", a);
                return 1;
            }

            controller = (unsigned)n;
        }
        else if(action == LIST && !dos64_stricmp(a, "ON"))
            action = ON;
        else if(action == LIST && !dos64_stricmp(a, "OFF"))
            action = OFF;
        else if(action == LIST && !dos64_stricmp(a, "SCAN"))
            action = SCAN;
        else if(action == SCAN && !have_seconds && isdigit((unsigned char)a[0]))
        {
            char         *end;
            unsigned long n = strtoul(a, &end, 10);

            if(*end || n < 1 || n > DOS64_BLUETOOTH_SCAN_SECONDS_MAX)
            {
                printf("Invalid parameter - %s\n", a);
                return 1;
            }

            seconds      = (unsigned)n;
            have_seconds = true;
        }
        else
        {
            printf("Invalid parameter - %s\n", a);
            return 1;
        }
    }

    switch(action)
    {
        case ON:
        case OFF:
            return power(controller - 1, action == ON);
        case SCAN:
            return scan(controller - 1, seconds);
        default:
            return list_controllers();
    }
}