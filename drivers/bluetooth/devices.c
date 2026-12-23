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
 * @file devices.c
 * @brief The devices a Bluetooth controller heard, and what each is (D359).
 *
 * A device's kind comes from its appearance (the Bluetooth SIG's Assigned Numbers, 2.6) when it advertised one, and
 * otherwise from its class of device (Assigned Numbers, 2.8): its major class, and for audio and peripherals its minor
 * class.
 */

#include "devices.h"

static bool same(const uint8_t *a, const uint8_t *b)
{
    for(int i = 0; i < 6; i++)
        if(a[i] != b[i]) return false;

    return true;
}

static uint8_t kind_of_appearance(uint16_t appearance)
{
    unsigned category = appearance >> 6, sub = appearance & 0x3F;

    switch(category)
    {
        case 0x00:
            return DOS64_BLUETOOTH_KIND_UNKNOWN;
        case 0x01:
            return DOS64_BLUETOOTH_KIND_PHONE;
        case 0x02:
            return DOS64_BLUETOOTH_KIND_COMPUTER;
        case 0x03:  // Watch.
        case 0x07:  // Eye-glasses.
            return DOS64_BLUETOOTH_KIND_WATCH;
        case 0x05:  // Display.
        case 0x27:  // Audio and video equipment.
        case 0x28:  // Display equipment.
            return DOS64_BLUETOOTH_KIND_DISPLAY;
        case 0x06:
            return DOS64_BLUETOOTH_KIND_REMOTE;
        case 0x08:  // Tag.
        case 0x09:  // Keyring.
            return DOS64_BLUETOOTH_KIND_TAG;
        case 0x0A:  // Media player.
        case 0x21:  // Audio sink.
        case 0x22:  // Audio source.
            return DOS64_BLUETOOTH_KIND_SPEAKER;
        case 0x0C:  // Thermometer.
        case 0x0D:  // Heart rate sensor.
        case 0x0E:  // Blood pressure.
        case 0x10:  // Glucose meter.
        case 0x11:  // Running and walking sensor.
        case 0x12:  // Cycling.
        case 0x31:  // Pulse oximeter.
        case 0x32:  // Weight scale.
            return DOS64_BLUETOOTH_KIND_HEALTH;
        case 0x0F:  // Human Interface Device.
            switch(sub)
            {
                case 0x01:
                    return DOS64_BLUETOOTH_KIND_KEYBOARD;
                case 0x02:  // Mouse.
                case 0x09:  // Touchpad.
                    return DOS64_BLUETOOTH_KIND_MOUSE;
                case 0x03:  // Joystick.
                case 0x04:  // Gamepad.
                    return DOS64_BLUETOOTH_KIND_GAMEPAD;
                case 0x05:  // Digitizer tablet.
                case 0x07:  // Digital pen.
                    return DOS64_BLUETOOTH_KIND_TABLET;
                case 0x0A:  // Presentation remote.
                    return DOS64_BLUETOOTH_KIND_REMOTE;
                default:
                    return DOS64_BLUETOOTH_KIND_INPUT;
            }
        case 0x25:  // Wearable audio device: earbuds, a headset, headphones.
        case 0x29:  // Hearing aid.
            return DOS64_BLUETOOTH_KIND_HEADSET;
        default:
            return DOS64_BLUETOOTH_KIND_OTHER;
    }
}

static uint8_t kind_of_class(uint32_t device_class)
{
    unsigned major = (device_class >> 8) & 0x1F, minor = (device_class >> 2) & 0x3F;

    switch(major)
    {
        case 0x00:  // Miscellaneous.
            return device_class ? DOS64_BLUETOOTH_KIND_OTHER : DOS64_BLUETOOTH_KIND_UNKNOWN;
        case 0x01:
            return DOS64_BLUETOOTH_KIND_COMPUTER;
        case 0x02:
            return DOS64_BLUETOOTH_KIND_PHONE;
        case 0x03:  // LAN and network access point.
            return DOS64_BLUETOOTH_KIND_NETWORK;
        case 0x04:  // Audio and video.
            switch(minor)
            {
                case 0x01:  // Wearable headset.
                case 0x02:  // Hands-free.
                case 0x06:  // Headphones.
                    return DOS64_BLUETOOTH_KIND_HEADSET;
                case 0x09:  // Set-top box.
                case 0x0B:  // VCR.
                case 0x0C:  // Video camera.
                case 0x0D:  // Camcorder.
                case 0x0E:  // Video monitor.
                case 0x0F:  // Video display and loudspeaker.
                case 0x10:  // Video conferencing.
                    return DOS64_BLUETOOTH_KIND_DISPLAY;
                case 0x12:  // Gaming and toy.
                    return DOS64_BLUETOOTH_KIND_TOY;
                default:  // Loudspeaker, portable audio, car audio, hi-fi, a microphone...
                    return DOS64_BLUETOOTH_KIND_SPEAKER;
            }
        case 0x05:  // Peripheral: bits 4 and 5 of the minor class keyboard and pointing, bits 0 to 3 the rest.
            switch(minor & 0x0F)
            {
                case 0x01:  // Joystick.
                case 0x02:  // Gamepad.
                    return DOS64_BLUETOOTH_KIND_GAMEPAD;
                case 0x03:
                    return DOS64_BLUETOOTH_KIND_REMOTE;
                case 0x05:  // Digitizer tablet.
                case 0x07:  // Digital pen.
                    return DOS64_BLUETOOTH_KIND_TABLET;
                default:
                    break;
            }

            switch(minor >> 4)
            {
                case 1:
                    return DOS64_BLUETOOTH_KIND_KEYBOARD;
                case 2:
                    return DOS64_BLUETOOTH_KIND_MOUSE;
                case 3:
                    return DOS64_BLUETOOTH_KIND_COMBO;
                default:
                    return DOS64_BLUETOOTH_KIND_INPUT;
            }
        case 0x06:  // Imaging: printers, scanners, cameras.
            return DOS64_BLUETOOTH_KIND_PRINTER;
        case 0x07:  // Wearable.
            return DOS64_BLUETOOTH_KIND_WATCH;
        case 0x08:
            return DOS64_BLUETOOTH_KIND_TOY;
        case 0x09:
            return DOS64_BLUETOOTH_KIND_HEALTH;
        case 0x1F:  // Uncategorized.
            return DOS64_BLUETOOTH_KIND_UNKNOWN;
        default:
            return DOS64_BLUETOOTH_KIND_OTHER;
    }
}

uint8_t bt_kind(uint32_t device_class, bool has_class, uint16_t appearance, bool has_appearance)
{
    uint8_t kind = has_appearance ? kind_of_appearance(appearance) : DOS64_BLUETOOTH_KIND_UNKNOWN;

    if(kind == DOS64_BLUETOOTH_KIND_UNKNOWN && has_class) kind = kind_of_class(device_class);

    return kind;
}

int bt_table_find(const bt_table *t, const uint8_t address[6], bool random)
{
    for(int i = 0; i < t->count; i++)
        if(t->devices[i].random == random && same(t->devices[i].address, address)) return i;

    return -1;
}

int bt_table_add(bt_table *t, const bt_heard *h, uint64_t now)
{
    bool random = h->address_type == BT_ADDRESS_LE_RANDOM;
    int  i      = bt_table_find(t, h->address, random);

    if(i < 0)
    {
        if(t->count < BT_DEVICES)
            i = t->count++;
        else
        {
            i = 0;

            for(int k = 1; k < t->count; k++)
                if(t->devices[k].heard < t->devices[i].heard) i = k;
        }

        bt_device *d = &t->devices[i];

        *d = (bt_device){.random = random, .rssi = DOS64_BLUETOOTH_NO_SIGNAL};

        for(int k = 0; k < 6; k++) d->address[k] = h->address[k];
    }

    bt_device *d = &t->devices[i];

    d->heard = now;
    d->flags |= h->address_type == BT_ADDRESS_BREDR ? DOS64_BLUETOOTH_DEVICE_BREDR : DOS64_BLUETOOTH_DEVICE_LE;

    if(random) d->flags |= DOS64_BLUETOOTH_DEVICE_RANDOM;
    if(h->flags & BT_HEARD_RSSI) d->rssi = h->rssi;
    if(h->flags & BT_HEARD_CONNECTABLE)
    {
        d->flags |= DOS64_BLUETOOTH_DEVICE_CONNECTABLE;
        d->connectable = now;
    }

    if(h->flags & BT_HEARD_CLASS)
    {
        d->device_class = h->device_class;
        d->flags |= DOS64_BLUETOOTH_DEVICE_CLASS;
    }

    if(h->flags & BT_HEARD_APPEARANCE)
    {
        d->appearance = h->appearance;
        d->flags |= DOS64_BLUETOOTH_DEVICE_APPEARANCE;
    }

    if(h->flags & BT_HEARD_PAGE)
    {
        d->page_scan_repetition_mode = h->page_scan_repetition_mode;
        d->clock_offset              = h->clock_offset;
        d->page_known                = true;
    }

    // A shortened name does not replace a whole one.
    bool complete = h->flags & BT_HEARD_NAME_COMPLETE;

    if((h->flags & BT_HEARD_NAME) && h->name[0] && (complete || !(d->flags & DOS64_BLUETOOTH_DEVICE_FULL_NAME)))
    {
        for(int k = 0; k <= BT_NAME_MAX; k++) d->name[k] = h->name[k];

        d->flags |= DOS64_BLUETOOTH_DEVICE_NAME | (complete ? DOS64_BLUETOOTH_DEVICE_FULL_NAME : 0);
    }

    d->kind = bt_kind(d->device_class, d->flags & DOS64_BLUETOOTH_DEVICE_CLASS, d->appearance,
                      d->flags & DOS64_BLUETOOTH_DEVICE_APPEARANCE);
    return i;
}

void bt_table_set_name(bt_table *t, int index, const char *name)
{
    bt_device *d = &t->devices[index];

    if(!name[0]) return;

    for(int k = 0; k <= BT_NAME_MAX; k++) d->name[k] = name[k];

    d->flags |= DOS64_BLUETOOTH_DEVICE_NAME | DOS64_BLUETOOTH_DEVICE_FULL_NAME;
}

/** Whether @p a goes before @p b: the stronger, those with a signal before those without, then the newer. */
static bool before(const bt_device *a, const bt_device *b)
{
    bool sa = a->rssi != DOS64_BLUETOOTH_NO_SIGNAL, sb = b->rssi != DOS64_BLUETOOTH_NO_SIGNAL;

    if(sa != sb) return sa;
    if(sa && a->rssi != b->rssi) return a->rssi > b->rssi;

    return a->heard > b->heard;
}

int bt_table_order(const bt_table *t, int order[BT_DEVICES])
{
    for(int i = 0; i < t->count; i++)
    {
        int k = i;

        // Insertion sort: 64 at most.
        while(k > 0 && before(&t->devices[i], &t->devices[order[k - 1]]))
        {
            order[k] = order[k - 1];
            k--;
        }

        order[k] = i;
    }

    return t->count;
}