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
 * @brief USB HID: keyboards, through the boot protocol, and mice and tablets, through their report descriptors;
 * joysticks and gamepads are gamepad.c's.
 */

#include <base/format.h>
#include <base/string.h>
#include <usb/hid.h>
#include <usb/hidjoy.h>

#include "arch/cpu.h"
#include "console/keyboard.h"
#include "core.h"
#include "core/log.h"
#include "core/work.h"
#include "dev/mouse.h"
#include "dev/timer.h"

/// Milliseconds to wait for SET_PROTOCOL, SET_IDLE and the LEDs' SET_REPORT. A device must answer a request without a
/// data stage within 50 ms; some never answer these class requests (a VIA Labs 2109:8888 on a real machine), and a
/// longer wait only holds up start-up and typing.
#define OPTIONAL_TIMEOUT 250
#include "mm/kheap.h"

/**
 * Sends one of the HID class requests a device may refuse or ignore, and logs which, and how, when it does: a stall
 * is the device's refusal, a timeout its silence, and either can tell why a device behind a hub misbehaves.
 */
static bool optional_request(usb_device *d, uint8_t request, uint16_t value, uint8_t interface, void *data,
                             uint16_t length, const char *name)
{
    int moved = usb_control_timeout(d, USB_TYPE_CLASS | USB_TYPE_INTERFACE, request, value, interface, data, length,
                                    OPTIONAL_TIMEOUT);

    if(moved == -2)
        klog("usb", "%s: %s of interface %u not answered in %u ms", d->name, name, interface, OPTIONAL_TIMEOUT);
    else if(moved < 0)
        klog("usb", "%s: %s of interface %u refused or failed", d->name, name, interface);

    return moved >= 0;
}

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
    bool     leds_failed;  ///< SET_REPORT of the LEDs failed once, and was logged: later failures are not.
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
            keyboard *k    = keyboards[i];
            uint8_t   leds = leds_wanted;  // Num 1, Caps 2, Scroll 4, as HID's LED usages go.

            if(k->leds_failed)
                usb_control_timeout(k->device, USB_TYPE_CLASS | USB_TYPE_INTERFACE, USB_HID_SET_REPORT, 2 << 8,
                                    k->interface, &leds, 1, OPTIONAL_TIMEOUT);
            else
                k->leds_failed = !optional_request(k->device, USB_HID_SET_REPORT, 2 << 8, k->interface, &leds, 1,
                                                   "SET_REPORT of the LEDs");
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

    // A boot keyboard's report descriptor has a Keyboard or a Keypad. One that has neither is not a keyboard, as Linux
    // sees it: VIA's hubs label their firmware interface a boot keyboard, give it only vendor reports, and answer no
    // boot request. One whose descriptor cannot be read still speaks the boot protocol.
    uint8_t *descriptor = interface->report_length ? kmalloc(interface->report_length) : NULL;
    bool     keys       = true;

    if(descriptor &&
       usb_control(d, USB_TYPE_IN | USB_TYPE_INTERFACE, USB_REQUEST_GET_DESCRIPTOR, USB_DESCRIPTOR_REPORT << 8,
                   interface->number, descriptor, interface->report_length) == interface->report_length)
        keys = usb_hid_has_application(descriptor, interface->report_length, USB_HID_USAGE_KEYBOARD) ||
               usb_hid_has_application(descriptor, interface->report_length, USB_HID_USAGE_KEYPAD);

    kfree(descriptor);

    if(!keys)
    {
        klog("usb", "%s: interface %u is labelled a boot keyboard, but its reports have no keys: left alone", d->name,
             interface->number);
        kfree(k);
        return false;
    }

    k->instance.detach = detach;
    k->device          = d;
    k->interface       = interface->number;

    // Boot reports, sent only when they change.
    optional_request(d, USB_HID_SET_PROTOCOL, 0, interface->number, NULL, 0, "SET_PROTOCOL (boot)");
    optional_request(d, USB_HID_SET_IDLE, 0, interface->number, NULL, 0, "SET_IDLE");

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

// ----- Mice and tablets

typedef struct
{
    usb_driver_instance instance;
    usb_hid_pointer     pointer;
    bool                boot;    ///< Boot protocol reports: buttons, X, Y and maybe a wheel, a byte each.
    int                 number;  ///< The kernel mouse's.
    char                name[24];
    uint8_t             logged;  ///< Reports written to the log so far, to see how a new pointer speaks.
} pointer;

static void pointer_report(void *context, const uint8_t *data, uint32_t length)
{
    pointer               *p = context;
    usb_hid_pointer_report r;

    // The first reports go to the log, raw: a pointer that does not move shows what it sends.
    if(p->logged < 3)
    {
        char   text[3 * 16 + 1];
        size_t used = 0;

        for(uint32_t i = 0; i < length && i < 16; i++)
            used += (size_t)base_snprintf(text + used, sizeof(text) - used, " %02x", data[i]);

        text[used] = '\0';
        klog("usb", "%s: report of %u bytes:%s", p->name, length, text);
        p->logged++;
    }

    if(p->boot)
    {
        if(length < 3) return;

        r = (usb_hid_pointer_report){
            .x = (int8_t)data[1], .y = (int8_t)data[2], .wheel = length > 3 ? (int8_t)data[3] : 0, .buttons = data[0]};
    }
    else if(!usb_hid_decode_pointer(&p->pointer, data, length, &r)) { return; }

    // HID's wheel turns away from the user; the kernel's steps count towards them.
    if(r.absolute)
        mouse_report_absolute(p->number, (uint32_t)r.x, (uint32_t)(p->pointer.x.maximum - p->pointer.x.minimum),
                              (uint32_t)r.y, (uint32_t)(p->pointer.y.maximum - p->pointer.y.minimum), -r.wheel,
                              r.buttons & 0x1F);
    else
        mouse_report(p->number, r.x, r.y, -r.wheel, r.buttons & 0x1F);
}

static void pointer_detach(usb_driver_instance *instance)
{
    pointer *p = (pointer *)instance;

    mouse_unregister(p->number);
    kfree(p);
}

static bool attach_pointer(usb_device *d, const usb_interface *interface, const usb_endpoint *in)
{
    pointer *p = kzalloc(sizeof(*p));
    int      slot;

    for(slot = 0; slot < 8 && d->drivers[slot]; slot++) {}

    if(!p || slot == 8)
    {
        kfree(p);
        return false;
    }

    // The report descriptor says where X, Y, the wheel and the buttons are.
    uint8_t *descriptor = interface->report_length ? kmalloc(interface->report_length) : NULL;
    bool     read = false, parsed = false;

    if(descriptor &&
       usb_control(d, USB_TYPE_IN | USB_TYPE_INTERFACE, USB_REQUEST_GET_DESCRIPTOR, USB_DESCRIPTOR_REPORT << 8,
                   interface->number, descriptor, interface->report_length) == interface->report_length)
    {
        read   = true;
        parsed = usb_hid_parse_pointer(descriptor, interface->report_length, &p->pointer);
    }

    kfree(descriptor);

    // A boot mouse whose report descriptor cannot be read still speaks the boot protocol. One whose descriptor has no
    // pointer is not a mouse, as Linux sees it: keyboards label their second interface a boot mouse and put media
    // keys behind it, which the boot protocol would turn off.
    bool boot_mouse = interface->subclass == 1 && interface->protocol == 2;

    if(!parsed && (!boot_mouse || read))
    {
        kfree(p);
        return false;
    }

    p->boot = !parsed;

    if(boot_mouse)
        optional_request(d, USB_HID_SET_PROTOCOL, parsed ? 1 : 0, interface->number, NULL, 0,
                         parsed ? "SET_PROTOCOL (report)" : "SET_PROTOCOL (boot)");

    optional_request(d, USB_HID_SET_IDLE, 0, interface->number, NULL, 0, "SET_IDLE");

    uint8_t buttons = parsed ? p->pointer.button_count : 3;
    bool    wheel   = parsed ? p->pointer.wheel.present : false;
    bool    tablet  = parsed && !p->pointer.x.relative;

    base_snprintf(p->name, sizeof(p->name), "USB %s %s", tablet ? "tablet" : "mouse", d->name);
    p->number = usb_configure_endpoint(d, in)
                    ? mouse_register(p->name, DOS64_MOUSE_USB, 0, buttons > 5 ? 5 : buttons, wheel)
                    : -1;

    if(p->number < 0)
    {
        kfree(p);
        return false;
    }

    p->instance.detach = pointer_detach;
    d->drivers[slot]   = &p->instance;

    usb_listen(d, in->address, in->max_packet ? in->max_packet : 8, pointer_report, p);
    klog("usb", "%s: %s%s", d->name, tablet ? "tablet" : "mouse", p->boot ? ", boot protocol" : "");

    if(parsed)
        klog("usb", "%s: report %u: buttons %u at bit %u, X %u bits at %u, Y %u bits at %u, wheel %u bits at %u",
             d->name, p->pointer.x.report_id, p->pointer.button_count, p->pointer.buttons.offset, p->pointer.x.size,
             p->pointer.x.offset, p->pointer.y.size, p->pointer.y.offset,
             p->pointer.wheel.present ? p->pointer.wheel.size : 0, p->pointer.wheel.offset);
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

    // Joysticks and gamepads (gamepad.c), graphics tablets' pens (tablet.c), then mice and tablets; other HID devices
    // have no driver.
    return usb_hid_joystick_probe(d, interface, in) || usb_tablet_probe(d, interface, in) ||
           attach_pointer(d, interface, in);
}