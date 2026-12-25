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
 * @file words.c
 * @brief BLUETOOTH's words and lists, which its command line and its full-screen view share.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "words.h"

const char *bt_version_name(uint8_t version)
{
    static const char *const names[] = {"1.0b", "1.1", "1.2", "2.0", "2.1", "3.0", "4.0", "4.1",
                                        "4.2",  "5.0", "5.1", "5.2", "5.3", "5.4", "6.0"};

    return version < sizeof(names) / sizeof(names[0]) ? names[version] : "?";
}

const char *bt_manufacturer_name(uint16_t id)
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

const char *bt_state_name(uint8_t state)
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

const char *bt_kind_name(uint8_t kind)
{
    static const char *const names[] = {"-",       "Computer", "Phone",  "Headset", "Speaker", "Keyboard", "Mouse",
                                        "Combo",   "Gamepad",  "Tablet", "Remote",  "Input",   "Display",  "Watch",
                                        "Printer", "Network",  "Health", "Toy",     "Tag",     "Other"};

    return kind < sizeof(names) / sizeof(names[0]) ? names[kind] : "Other";
}

const char *bt_type_name(uint16_t flags)
{
    bool bredr = flags & DOS64_BLUETOOTH_DEVICE_BREDR, le = flags & DOS64_BLUETOOTH_DEVICE_LE;

    return bredr && le ? "BR/EDR, LE" : bredr ? "BR/EDR" : flags & DOS64_BLUETOOTH_DEVICE_RANDOM ? "LE random" : "LE";
}

const char *bt_connection_name(uint16_t flags)
{
    return !(flags & DOS64_BLUETOOTH_DEVICE_CONNECTED) ? "Not connected"
           : flags & DOS64_BLUETOOTH_DEVICE_ENCRYPTED  ? "Connected, encrypted"
                                                       : "Connected";
}

const char *bt_failure_text(uint8_t failure)
{
    switch(failure)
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

void bt_address_text(const uint8_t a[6], char text[BT_ADDRESS_TEXT])
{ snprintf(text, BT_ADDRESS_TEXT, "%02X:%02X:%02X:%02X:%02X:%02X", a[0], a[1], a[2], a[3], a[4], a[5]); }

bool bt_parse_address(const char *text, uint8_t address[6])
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

void bt_signal_text(int8_t signal, char *text, size_t size)
{
    if(signal == DOS64_BLUETOOTH_NO_SIGNAL)
        snprintf(text, size, "-");
    else
        snprintf(text, size, "%d dBm", signal);
}

void bt_battery_text(const dos64_bluetooth_device *device, char *text, size_t size)
{
    if(device->flags & DOS64_BLUETOOTH_DEVICE_BATTERY)
        snprintf(text, size, "%u%%", device->battery);
    else
        snprintf(text, size, "-");
}

unsigned bt_pick(const dos64_bluetooth_device *devices, unsigned total, bt_which which, unsigned *items)
{
    unsigned n    = 0;
    uint16_t flag = which == BT_HEARD ? DOS64_BLUETOOTH_DEVICE_HEARD : DOS64_BLUETOOTH_DEVICE_PAIRED;

    for(unsigned i = 0; i < total; i++)
        if(devices[i].flags & flag) items[n++] = i;

    return n;
}

int bt_find(const dos64_bluetooth_device *devices, const unsigned *items, unsigned count, const uint8_t address[6])
{
    for(unsigned i = 0; i < count; i++)
        if(!memcmp(devices[items[i]].address, address, 6)) return (int)i;

    return -1;
}

int bt_bar_item(const char *const *items, unsigned count, int start, int column)
{
    int at = start;

    for(unsigned i = 0; i < count; i++)
    {
        int width = (int)strlen(items[i]);

        if(column >= at && column < at + width) return (int)i;

        at += width + 2;
    }

    return -1;
}