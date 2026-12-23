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
 * @brief BLUETOOTH.EXE: the Bluetooth controllers, turned on and off, the devices around them, and the paired ones
 * (D358, D359, D374).
 *
 *     BLUETOOTH [ON | OFF] [/C:n]
 *     BLUETOOTH SCAN [seconds] [/C:n]
 *     BLUETOOTH PAIR address [/BR | /LE] [/C:n]
 *     BLUETOOTH PAIRED [/C:n]
 *     BLUETOOTH CONNECT | DISCONNECT | FORGET address [/C:n]
 *     BLUETOOTH VISIBLE [seconds | OFF] [/C:n]
 *
 * Alone, it lists the controllers; ON and OFF turn one on and off; SCAN scans for the devices around it and lists
 * them, with their addresses, what they are, their signals and their names. PAIR pairs a device, showing the number to
 * compare or the passkey to type; PAIRED lists the paired devices and whether they are connected; CONNECT, DISCONNECT
 * and FORGET do as they say. VISIBLE lets other devices find the computer and pair with it (visible.c).
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#include "visible.h"

#define NAME_COLUMNS 26  ///< Characters of a name shown in the list of devices.
#define LIST_MAX     (DOS64_BLUETOOTH_DEVICES_MAX + DOS64_BLUETOOTH_PAIRED_MAX)
#define KEY_ESC      0x1B

static void usage(void)
{
    printf("Shows the Bluetooth controllers, turns them on and off, finds the devices\n"
           "around them, and pairs, connects and forgets them.\n\n"
           "BLUETOOTH [ON | OFF] [/C:n]\n"
           "BLUETOOTH SCAN [seconds] [/C:n]\n"
           "BLUETOOTH PAIR address [/BR | /LE] [/C:n]\n"
           "BLUETOOTH PAIRED [/C:n]\n"
           "BLUETOOTH CONNECT | DISCONNECT | FORGET address [/C:n]\n"
           "BLUETOOTH VISIBLE [seconds | OFF] [/C:n]\n\n"
           "  ON          Turns the controller on.\n"
           "  OFF         Turns the controller off: it finds nothing and nothing finds it.\n"
           "  SCAN        Finds the devices around the controller and lists them.\n"
           "  seconds     How long SCAN looks for each kind of device, 10 unless told,\n"
           "              60 at most; how long VISIBLE lets the computer be found, 120\n"
           "              unless told, 300 at most.\n"
           "  PAIR        Pairs the device, which must be in pairing mode.\n"
           "  PAIRED      Lists the paired devices, and whether they are connected.\n"
           "  CONNECT     Connects a paired device.\n"
           "  DISCONNECT  Disconnects a device.\n"
           "  FORGET      Forgets a paired device and its keys.\n"
           "  VISIBLE     Lets other devices find the computer and pair with it, until one\n"
           "              is paired; OFF ends it.\n"
           "  address     The device's, as SCAN lists it: 00:11:22:33:44:55.\n"
           "  /BR         Pairs over classic Bluetooth (BR/EDR).\n"
           "  /LE         Pairs over Bluetooth Low Energy.\n"
           "  /C:n        The controller, from 1, as BLUETOOTH alone lists them; 1 unless\n"
           "              told.\n\n"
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

    static dos64_bluetooth_device devices[LIST_MAX];
    int64_t                       total = dos64_bluetooth_devices(index, devices, LIST_MAX);
    int64_t                       n     = 0;

    if(total < 0)
    {
        printf("The Bluetooth controller went away\n");
        return 2;
    }

    // The devices heard: those paired but not heard come after them.
    while(n < total && n < LIST_MAX && devices[n].flags & DOS64_BLUETOOTH_DEVICE_HEARD) n++;

    if(!n)
    {
        printf("No Bluetooth device was found\n");
        return 0;
    }

    printf("Address            Type        Kind      Signal   Name\n");

    for(int64_t i = 0; i < n; i++)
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
        printf("%s\n", d->flags & DOS64_BLUETOOTH_DEVICE_PAIRED ? " (paired)" : "");
    }

    printf("\n%d Bluetooth device%s found\n", (int)n, n == 1 ? "" : "s");
    return 0;
}

/** Reads an address written as SCAN lists it, 00:11:22:33:44:55 (or with dashes). */
static bool parse_address(const char *text, uint8_t address[6])
{
    for(int i = 0; i < 6; i++)
    {
        if(!isxdigit((unsigned char)text[0]) || !isxdigit((unsigned char)text[1])) return false;

        char digits[3] = {text[0], text[1], 0};

        address[i] = (uint8_t)strtoul(digits, NULL, 16);
        text += 2;

        if(i < 5)
        {
            if(*text != ':' && *text != '-') return false;

            text++;
        }
    }

    return *text == '\0';
}

/** Says why a call about controller @p index failed: the exit code. */
static int controller_error(int64_t r)
{
    if(r == -DOS64_E_NO_MORE_FILES)
    {
        printf("No such Bluetooth controller\n");
        return 1;
    }

    if(r == -DOS64_E_NOT_READY)
        printf("The Bluetooth controller is off: BLUETOOTH ON turns it on\n");
    else if(r == -DOS64_E_WOULD_BLOCK)
        printf("The Bluetooth controller is connecting another device: try again\n");
    else
        printf("The Bluetooth controller does not answer (error %d)\n", (int)-r);

    return 2;
}

/** The next key typed, its character, without waiting: 0 for none. */
static int key(void)
{
    int64_t k = dos64_keyboard_read();

    return k < 0 ? 0 : (int)(k & 0xFF) ? (int)(k & 0xFF) : 0x100 | (int)((k >> 8) & 0xFF);
}

/** A key's character in upper case; extended keys as they are. */
static int upper(int k) { return k > 0 && k < 0x100 ? toupper(k) : k; }

static const char *failure_text(const dos64_bluetooth_pairing *p)
{
    switch(p->failure)
    {
        case DOS64_BLUETOOTH_FAILURE_CANCELLED:
            return "it was given up";
        case DOS64_BLUETOOTH_FAILURE_REFUSED:
            return "the device refused";
        case DOS64_BLUETOOTH_FAILURE_TIMEOUT:
            return "the device stopped answering";
        case DOS64_BLUETOOTH_FAILURE_AUTHENTICATION:
            return "the numbers or the passkey did not match";
        case DOS64_BLUETOOTH_FAILURE_CONNECTION:
            return "the device could not be connected, or went away";
        case DOS64_BLUETOOTH_FAILURE_NOT_SUPPORTED:
            return "the device asks for a way of pairing DOS64 does not have";
        case DOS64_BLUETOOTH_FAILURE_PROTOCOL:
            return "the device answered out of turn, or with what makes no sense";
        default:
            return "for no reason told";
    }
}

/** Asks the user for the passkey the device shows: false when given up. */
static bool read_passkey(unsigned index, uint32_t *passkey)
{
    char typed[7];
    int  length = 0;

    printf("Type the passkey the device shows, then press Enter: ");
    fflush(stdout);

    for(;;)
    {
        dos64_bluetooth_pairing p = {.size = sizeof(p)};

        if(dos64_bluetooth_pairing_info(index, &p, DOS64_BLUETOOTH_ANSWER_NONE, 0) < 0 ||
           p.state != DOS64_BLUETOOTH_PAIRING_ENTER)
        {
            putchar('\n');
            return false;
        }

        int k = key();

        if(!k)
        {
            dos64_sleep(50);
            continue;
        }

        if(k == KEY_ESC)
        {
            putchar('\n');
            return false;
        }

        if(k == '\r' && length)
        {
            typed[length] = '\0';
            *passkey      = (uint32_t)strtoul(typed, NULL, 10);
            putchar('\n');
            return true;
        }

        if(k == '\b' && length)
        {
            length--;
            printf("\b \b");
        }
        else if(k < 0x100 && isdigit(k) && length < 6)
        {
            typed[length++] = (char)k;
            putchar(k);
        }

        fflush(stdout);
    }
}

static int pair(unsigned index, const uint8_t address[6], uint8_t type)
{
    dos64_bluetooth_address device = {.type = type};

    memcpy(device.address, address, 6);

    int64_t r = dos64_bluetooth_pair(index, &device, DOS64_BLUETOOTH_PAIR_INTERACTIVE);

    if(r == -DOS64_E_ACCESS_DENIED)
    {
        printf("Another device is being paired\n");
        return 2;
    }

    if(r == -DOS64_E_NOT_SUPPORTED)
    {
        printf("The Bluetooth controller does not speak the device's kind of Bluetooth\n");
        return 2;
    }

    if(r < 0) return controller_error(r);

    printf("Pairing with ");
    print_address(address);
    printf(" (Esc gives up)\n");

    uint8_t shown = DOS64_BLUETOOTH_PAIRING_NONE, keys = 0;

    for(;;)
    {
        dos64_bluetooth_pairing p = {.size = sizeof(p)};

        if(dos64_bluetooth_pairing_info(index, &p, DOS64_BLUETOOTH_ANSWER_NONE, 0) < 0)
        {
            printf("The Bluetooth controller went away\n");
            return 2;
        }

        if(p.state != shown)
        {
            if(shown == DOS64_BLUETOOTH_PAIRING_DISPLAY) putchar('\n');

            shown = p.state;

            switch(p.state)
            {
                case DOS64_BLUETOOTH_PAIRING_CONNECTING:
                    printf("Connecting...\n");
                    break;
                case DOS64_BLUETOOTH_PAIRING_WORKING:
                    printf("Pairing...\n");
                    break;
                case DOS64_BLUETOOTH_PAIRING_COMPARE:
                {
                    printf("Does the device show %06lu? (Y/N) ", (unsigned long)p.value);
                    fflush(stdout);

                    int k;

                    while((k = upper(key())) != 'Y' && k != 'N' && k != KEY_ESC)
                    {
                        dos64_bluetooth_pairing now = {.size = sizeof(now)};

                        // The device may give up first.
                        if(dos64_bluetooth_pairing_info(index, &now, DOS64_BLUETOOTH_ANSWER_NONE, 0) < 0 ||
                           now.state != DOS64_BLUETOOTH_PAIRING_COMPARE)
                            break;

                        dos64_sleep(50);
                    }

                    printf("%s\n", k == 'Y' ? "Y" : k == 'N' ? "N" : "");

                    if(k == 'Y' || k == 'N' || k == KEY_ESC)
                        dos64_bluetooth_pairing_info(
                            index, &p, k == 'Y' ? DOS64_BLUETOOTH_ANSWER_YES : DOS64_BLUETOOTH_ANSWER_NO, 0);

                    continue;
                }
                case DOS64_BLUETOOTH_PAIRING_DISPLAY:
                    printf("On the device's keyboard, type %06lu, then press Enter: ", (unsigned long)p.value);
                    keys = 0;
                    break;
                case DOS64_BLUETOOTH_PAIRING_ENTER:
                {
                    uint32_t passkey;

                    if(read_passkey(index, &passkey))
                        dos64_bluetooth_pairing_info(index, &p, DOS64_BLUETOOTH_ANSWER_PASSKEY, passkey);
                    else
                        dos64_bluetooth_pairing_info(index, &p, DOS64_BLUETOOTH_ANSWER_NO, 0);

                    continue;
                }
                case DOS64_BLUETOOTH_PAIRING_DONE:
                    printf("Paired with ");
                    print_address(p.address);

                    if(p.name[0])
                    {
                        printf(", ");
                        print_name(p.name, NAME_COLUMNS);
                    }

                    printf(" (%s%s)\n", p.flags & DOS64_BLUETOOTH_PAIRED_AUTHENTICATED ? "authenticated" : "Just Works",
                           p.flags & DOS64_BLUETOOTH_PAIRED_SECURE ? ", Secure Connections" : "");
                    return 0;
                case DOS64_BLUETOOTH_PAIRING_FAILED:
                    printf("Pairing failed: %s", failure_text(&p));

                    if(p.reason) printf(" (%02X)", p.reason);

                    printf("\n");
                    return 2;
                default:
                    break;
            }

            fflush(stdout);
        }

        // The digits the device's user types, where its keyboard tells them.
        if(p.state == DOS64_BLUETOOTH_PAIRING_DISPLAY && p.keys != keys)
        {
            while(keys < p.keys)
            {
                putchar('*');
                keys++;
            }

            while(keys > p.keys)
            {
                printf("\b \b");
                keys--;
            }

            fflush(stdout);
        }

        if(key() == KEY_ESC)
        {
            dos64_bluetooth_pairing_info(index, &p, DOS64_BLUETOOTH_ANSWER_NO, 0);
            continue;
        }

        dos64_sleep(100);
    }
}

static int paired(unsigned index)
{
    static dos64_bluetooth_device devices[LIST_MAX];
    int64_t                       total = dos64_bluetooth_devices(index, devices, LIST_MAX);
    int                           n     = 0;

    if(total < 0) return controller_error(total);

    for(int64_t i = 0; i < total && i < LIST_MAX; i++)
    {
        const dos64_bluetooth_device *d = &devices[i];

        if(!(d->flags & DOS64_BLUETOOTH_DEVICE_PAIRED)) continue;

        if(!n++) printf("Address            Type        Kind      State                 Name\n");

        bool bredr = d->flags & DOS64_BLUETOOTH_DEVICE_BREDR, le = d->flags & DOS64_BLUETOOTH_DEVICE_LE;

        print_address(d->address);
        printf("  %-10s  %-8s  %-20s  ",
               bredr && le                                ? "BR/EDR, LE"
               : bredr                                    ? "BR/EDR"
               : d->flags & DOS64_BLUETOOTH_DEVICE_RANDOM ? "LE random"
                                                          : "LE",
               kind_name(d->kind),
               !(d->flags & DOS64_BLUETOOTH_DEVICE_CONNECTED) ? "Not connected"
               : d->flags & DOS64_BLUETOOTH_DEVICE_ENCRYPTED  ? "Connected, encrypted"
                                                              : "Connected");
        print_name(d->name[0] ? d->name : "-", NAME_COLUMNS);
        putchar('\n');
    }

    if(!n)
        printf("No device is paired with the Bluetooth controller\n");
    else
        printf("\n%d paired device%s\n", n, n == 1 ? "" : "s");

    return 0;
}

/** The device of @p address in the controller's list: its flags, 0 when it is not there. */
static uint16_t device_flags(unsigned index, const uint8_t address[6])
{
    static dos64_bluetooth_device devices[LIST_MAX];
    int64_t                       total = dos64_bluetooth_devices(index, devices, LIST_MAX);

    for(int64_t i = 0; i < total && i < LIST_MAX; i++)
        if(!memcmp(devices[i].address, address, 6)) return devices[i].flags;

    return 0;
}

static int connect_device(unsigned index, const uint8_t address[6])
{
    dos64_bluetooth_address device = {.type = DOS64_BLUETOOTH_ADDRESS_ANY};

    memcpy(device.address, address, 6);

    int64_t r = dos64_bluetooth_connect(index, &device);

    if(r == -DOS64_E_FILE_NOT_FOUND)
    {
        printf("The device is not paired, or was not heard: BLUETOOTH SCAN finds it\n");
        return 2;
    }

    if(r == -DOS64_E_ALREADY_ASSIGNED)
    {
        printf("The device is connected already\n");
        return 0;
    }

    if(r < 0) return controller_error(r);

    printf("Connecting to ");
    print_address(address);
    fflush(stdout);

    // Connected, then encrypted with the pairing's keys; 30 seconds at most.
    for(int i = 0; i < 60; i++)
    {
        uint16_t flags = device_flags(index, address);

        if((flags & DOS64_BLUETOOTH_DEVICE_CONNECTED) && (flags & DOS64_BLUETOOTH_DEVICE_ENCRYPTED))
        {
            printf("\nConnected, encrypted\n");
            return 0;
        }

        dos64_sleep(500);

        if(i % 2) putchar('.');

        fflush(stdout);
    }

    printf("\n%s\n", device_flags(index, address) & DOS64_BLUETOOTH_DEVICE_CONNECTED
                         ? "Connected, but not encrypted: the device may have lost its keys"
                         : "The device did not answer");
    return 2;
}

static int disconnect_or_forget(unsigned index, const uint8_t address[6], bool forget)
{
    dos64_bluetooth_address device = {.type = DOS64_BLUETOOTH_ADDRESS_ANY};

    memcpy(device.address, address, 6);

    int64_t r = forget ? dos64_bluetooth_forget(index, &device) : dos64_bluetooth_disconnect(index, &device);

    if(r == -DOS64_E_FILE_NOT_FOUND)
    {
        printf("The device is not paired\n");
        return 2;
    }

    if(r == -DOS64_E_NOT_CONNECTED)
    {
        printf("The device is not connected\n");
        return 2;
    }

    if(r < 0) return controller_error(r);

    print_address(address);
    printf(forget ? " forgotten\n" : " disconnected\n");
    return 0;
}

int main(int argc, char **argv)
{
    enum
    {
        LIST,
        ON,
        OFF,
        SCAN,
        PAIR,
        PAIRED,
        CONNECT,
        DISCONNECT,
        FORGET,
        VISIBLE
    } action = LIST;

    unsigned seconds = 0, controller = 1;
    bool     have_seconds = false, have_address = false, off = false;
    uint8_t  address[6], type = DOS64_BLUETOOTH_ADDRESS_ANY;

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
        else if(action == LIST && !dos64_stricmp(a, "PAIR"))
            action = PAIR;
        else if(action == LIST && !dos64_stricmp(a, "PAIRED"))
            action = PAIRED;
        else if(action == LIST && !dos64_stricmp(a, "CONNECT"))
            action = CONNECT;
        else if(action == LIST && !dos64_stricmp(a, "DISCONNECT"))
            action = DISCONNECT;
        else if(action == LIST && !dos64_stricmp(a, "FORGET"))
            action = FORGET;
        else if(action == LIST && !dos64_stricmp(a, "VISIBLE"))
            action = VISIBLE;
        else if(action == VISIBLE && !have_seconds && !dos64_stricmp(a, "OFF"))
            have_seconds = off = true;
        else if(action == PAIR && (!dos64_stricmp(a, "/BR") || !dos64_stricmp(a, "/LE")))
            type =
                toupper((unsigned char)a[1]) == 'B' ? DOS64_BLUETOOTH_ADDRESS_BREDR : DOS64_BLUETOOTH_ADDRESS_LE_PUBLIC;
        else if((action == PAIR || action == CONNECT || action == DISCONNECT || action == FORGET) && !have_address &&
                parse_address(a, address))
            have_address = true;
        else if((action == SCAN || action == VISIBLE) && !have_seconds && isdigit((unsigned char)a[0]))
        {
            char         *end;
            unsigned long n = strtoul(a, &end, 10);

            if(*end || n < 1 ||
               n > (action == SCAN ? DOS64_BLUETOOTH_SCAN_SECONDS_MAX : DOS64_BLUETOOTH_VISIBLE_SECONDS_MAX))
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

    if((action == PAIR || action == CONNECT || action == DISCONNECT || action == FORGET) && !have_address)
    {
        printf("Required parameter missing - address\n");
        return 1;
    }

    // /LE pairs at the address as it was heard: public, or random.
    if(type == DOS64_BLUETOOTH_ADDRESS_LE_PUBLIC)
    {
        uint16_t flags = device_flags(controller - 1, address);

        if(flags & DOS64_BLUETOOTH_DEVICE_RANDOM) type = DOS64_BLUETOOTH_ADDRESS_LE_RANDOM;
    }

    switch(action)
    {
        case PAIR:
            return pair(controller - 1, address, type);
        case PAIRED:
            return paired(controller - 1);
        case CONNECT:
            return connect_device(controller - 1, address);
        case DISCONNECT:
        case FORGET:
            return disconnect_or_forget(controller - 1, address, action == FORGET);
        case ON:
        case OFF:
            return power(controller - 1, action == ON);
        case SCAN:
            return scan(controller - 1, seconds);
        case VISIBLE:
            return bluetooth_visible(controller - 1, off ? 0 : seconds ? seconds : DOS64_BLUETOOTH_VISIBLE_SECONDS);
        default:
            return list_controllers();
    }
}