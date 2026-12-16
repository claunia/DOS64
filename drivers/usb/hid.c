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
 * @file hid.c
 * @brief USB HID: keyboards, through the boot protocol.
 */

#include <base/string.h>
#include <usb/hid.h>

#include "arch/cpu.h"
#include "console/keyboard.h"
#include "core.h"
#include "core/log.h"
#include "core/work.h"
#include "dev/timer.h"
#include "mm/kheap.h"

#define MAX_KEYBOARDS 4

typedef struct
{
    usb_driver_instance instance;
    usb_device         *device;
    uint8_t             interface;
    uint8_t             report[8];  ///< The last report.

    // Keys repeat in software, as a USB keyboard sends a report only when something changes.
    uint8_t  repeat_key;
    uint64_t repeat_at;
} keyboard;

static keyboard     *keyboards[MAX_KEYBOARDS];
static volatile bool leds_queued;
static uint8_t       leds_wanted;
static bool          tick_installed;

/** The PS/2 typematic settings, as milliseconds: the delay before the first repeat, and between repeats. */
static void typematic(uint64_t *delay, uint64_t *period)
{
    uint32_t rate, wait;

    keyboard_get_typematic(&rate, &wait);

    uint32_t code = 32 - rate;

    *delay  = wait * 250ULL;
    *period = (8 + (code & 7)) * (1ULL << (code >> 3 & 3)) * 417ULL / 100;
}

static void key(uint8_t code, bool released, void *context)
{
    keyboard *k = context;

    keyboard_key((kbd_event){.key = code, .released = released});

    bool modifier = code == KEY_LEFT_CTRL || code == KEY_RIGHT_CTRL || code == KEY_LEFT_SHIFT ||
                    code == KEY_RIGHT_SHIFT || code == KEY_LEFT_ALT || code == KEY_RIGHT_ALT ||
                    code == KEY_LEFT_WINDOWS || code == KEY_RIGHT_WINDOWS;

    if(released && code == k->repeat_key)
        k->repeat_key = 0;
    else if(!released && !modifier && code != KEY_PAUSE && code != KEY_BREAK)
    {
        uint64_t delay, period;

        typematic(&delay, &period);
        k->repeat_key = code;
        k->repeat_at  = timer_ticks() + delay;
    }
}

static void report(void *context, const uint8_t *data, uint32_t length)
{
    keyboard *k      = context;
    uint8_t   now[8] = {0};

    base_memcpy(now, data, length < 8 ? length : 8);
    usb_hid_keyboard_changes(k->report, now, key, k);

    if(now[2] != 0x01) base_memcpy(k->report, now, 8);
}

static void tick(uint64_t ticks)
{
    for(int i = 0; i < MAX_KEYBOARDS; i++)
    {
        keyboard *k = keyboards[i];

        if(k && k->repeat_key && ticks >= k->repeat_at)
        {
            uint64_t delay, period;

            typematic(&delay, &period);
            keyboard_key((kbd_event){.key = k->repeat_key});
            k->repeat_at = ticks + (period ? period : 1);
        }
    }
}

/** Sends the lock LEDs to every keyboard, as an output report; outside interrupt context. */
static void leds_work(void *argument)
{
    (void)argument;
    leds_queued = false;

    for(int i = 0; i < MAX_KEYBOARDS; i++)
        if(keyboards[i])
        {
            uint8_t leds = leds_wanted;  // Num 1, Caps 2, Scroll 4, as HID's LED usages go.

            usb_control(keyboards[i]->device, USB_TYPE_CLASS | USB_TYPE_INTERFACE, USB_HID_SET_REPORT, 2 << 8,
                        keyboards[i]->interface, &leds, 1);
        }
}

static void leds(uint8_t locks)
{
    leds_wanted = (uint8_t)((locks & 2 ? 1 : 0) | (locks & 4 ? 2 : 0) | (locks & 1 ? 4 : 0));

    if(!leds_queued) leds_queued = work_defer(leds_work, NULL);
}

static void detach(usb_driver_instance *instance)
{
    keyboard *k     = (keyboard *)instance;
    bool      other = false;
    uint64_t  flags = cpu_save_flags_and_disable();

    for(int i = 0; i < MAX_KEYBOARDS; i++)
    {
        if(keyboards[i] == k) keyboards[i] = NULL;
        if(keyboards[i]) other = true;
    }

    cpu_restore_flags(flags);

    if(!other) keyboard_remove_leds(leds);

    kfree(k);
}

static bool attach_keyboard(usb_device *d, const usb_interface *interface, const usb_endpoint *in)
{
    keyboard *k    = kzalloc(sizeof(*k));
    int       slot = -1;

    for(int i = 0; i < MAX_KEYBOARDS && slot < 0; i++)
        if(!keyboards[i]) slot = i;

    if(!k || slot < 0)
    {
        kfree(k);
        return false;
    }

    k->instance.detach = detach;
    k->device          = d;
    k->interface       = interface->number;

    // Boot reports, sent only when they change.
    usb_control(d, USB_TYPE_CLASS | USB_TYPE_INTERFACE, USB_HID_SET_PROTOCOL, 0, interface->number, NULL, 0);
    usb_control(d, USB_TYPE_CLASS | USB_TYPE_INTERFACE, USB_HID_SET_IDLE, 0, interface->number, NULL, 0);

    if(!usb_configure_endpoint(d, in))
    {
        kfree(k);
        return false;
    }

    bool first = true;

    for(int i = 0; i < MAX_KEYBOARDS; i++)
        if(keyboards[i]) first = false;

    keyboards[slot] = k;

    for(int i = 0; i < 8; i++)
        if(!d->drivers[i])
        {
            d->drivers[i] = &k->instance;
            break;
        }

    if(!tick_installed) tick_installed = timer_on_tick(tick);
    if(first) keyboard_add_leds(leds);

    usb_listen(d, in->address, 8, report, k);
    klog("usb", "%s: keyboard", d->name);
    return true;
}

bool usb_hid_probe(usb_device *d, const usb_interface *interface)
{
    if(interface->interface_class != USB_CLASS_HID) return false;

    const usb_endpoint *in = NULL;

    for(int i = 0; i < interface->endpoint_count && !in; i++)
        if(interface->endpoints[i].type == USB_ENDPOINT_INTERRUPT && interface->endpoints[i].address & 0x80)
            in = &interface->endpoints[i];

    if(!in) return false;

    // Boot keyboards.
    if(interface->subclass == 1 && interface->protocol == 1) return attach_keyboard(d, interface, in);

    return false;
}