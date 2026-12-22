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
 * @file gamepad.c
 * @brief USB joysticks and gamepads of the HID class, read from their report descriptors (D349), which hand their
 * reports to the kernel's joystick interface.
 *
 * The HID driver offers each interface it finds no keyboard on here first; one whose report descriptor has a joystick,
 * game pad or multi-axis application collection is taken, and one without goes on to be a mouse or a tablet.
 */

#include <base/format.h>
#include <base/string.h>
#include <usb/hidjoy.h>

#include "core.h"
#include "core/log.h"
#include "dev/joystick.h"
#include "mm/kheap.h"

/// Milliseconds to wait for SET_IDLE, which some gamepads do not answer.
#define OPTIONAL_TIMEOUT 250

/** The product's name from its string descriptor, in ASCII, or @p fallback. */
static void product_name(usb_device *d, char *out, size_t size, const char *fallback)
{
    uint8_t string[98];
    int got = d->descriptor.product_string
                  ? usb_control(d, USB_TYPE_IN, USB_REQUEST_GET_DESCRIPTOR,
                                (uint16_t)(USB_DESCRIPTOR_STRING << 8 | d->descriptor.product_string), 0x0409, string,
                                sizeof(string))
                  : -1;
    size_t used = 0;

    // UTF-16LE after a 2-byte header; what is not ASCII becomes '?', and trailing spaces go.
    for(int i = 2; got > 2 && i + 1 < got && i + 1 < string[0] && used + 1 < size; i += 2)
        out[used++] = string[i + 1] || string[i] < 0x20 || string[i] > 0x7E ? '?' : (char)string[i];

    while(used && out[used - 1] == ' ') used--;

    out[used] = '\0';

    if(!used) base_strlcpy(out, fallback, size);
}

// ----- HID joysticks and gamepads

typedef struct
{
    usb_driver_instance instance;
    usb_hid_joystick    joystick;
    int                 number;  ///< The kernel's.
} hid_joystick;

/** The kernel's kind of axis for a HID usage. */
static uint8_t axis_kind(uint32_t usage)
{
    switch(usage)
    {
        case USB_HID_USAGE_RUDDER:
            return DOS64_JOYSTICK_AXIS_RUDDER;
        case USB_HID_USAGE_THROTTLE:
            return DOS64_JOYSTICK_AXIS_THROTTLE;
        case USB_HID_USAGE_ACCELERATOR:
            return DOS64_JOYSTICK_AXIS_ACCELERATOR;
        case USB_HID_USAGE_BRAKE:
            return DOS64_JOYSTICK_AXIS_BRAKE;
        case USB_HID_USAGE_STEERING:
            return DOS64_JOYSTICK_AXIS_STEERING;
        default:
            // Generic Desktop's X (0x30) to Wheel (0x38), in the kernel's order.
            return (uint8_t)(DOS64_JOYSTICK_AXIS_X + (usage - USB_HID_USAGE_X));
    }
}

static void hid_report(void *context, const uint8_t *data, uint32_t length)
{
    hid_joystick           *j = context;
    usb_hid_joystick_report r;

    if(usb_hid_decode_joystick(&j->joystick, data, length, &r)) joystick_report(j->number, r.axes, r.hats, r.buttons);
}

static void hid_detach(usb_driver_instance *instance)
{
    hid_joystick *j = (hid_joystick *)instance;

    joystick_unregister(j->number);
    kfree(j);
}

bool usb_hid_joystick_probe(usb_device *d, const usb_interface *interface, const usb_endpoint *in)
{
    int slot;

    for(slot = 0; slot < 8 && d->drivers[slot]; slot++) {}

    if(slot == 8 || !interface->report_length) return false;

    uint8_t      *descriptor = kmalloc(interface->report_length);
    hid_joystick *j          = kzalloc(sizeof(*j));
    bool          parsed     = false;

    if(descriptor && j &&
       usb_control(d, USB_TYPE_IN | USB_TYPE_INTERFACE, USB_REQUEST_GET_DESCRIPTOR, USB_DESCRIPTOR_REPORT << 8,
                   interface->number, descriptor, interface->report_length) == interface->report_length)
        parsed = usb_hid_parse_joystick(descriptor, interface->report_length, &j->joystick);

    kfree(descriptor);

    if(!parsed)
    {
        kfree(j);
        return false;
    }

    const usb_hid_joystick *h    = &j->joystick;
    joystick_description    desc = {.kind         = DOS64_JOYSTICK_HID,
                                    .vendor       = d->descriptor.vendor,
                                    .product      = d->descriptor.product,
                                    .axis_count   = h->axis_count,
                                    .hat_count    = h->hat_count,
                                    .button_count = h->button_count};

    product_name(d, desc.name, sizeof(desc.name),
                 h->application == USB_HID_USAGE_JOYSTICK ? "USB joystick" : "USB gamepad");

    // Until JOYSTICK calibrates it, an axis's centre is the middle of its logical range.
    for(int i = 0; i < h->axis_count; i++)
    {
        int32_t minimum = h->axes[i].minimum, maximum = h->axes[i].maximum;

        desc.axes[i]        = axis_kind(h->axis_usages[i]);
        desc.calibration[i] = (dos64_joystick_axis_calibration){
            .minimum = minimum, .center = (int32_t)(((int64_t)minimum + maximum + 1) / 2), .maximum = maximum};
    }

    usb_control_timeout(d, USB_TYPE_CLASS | USB_TYPE_INTERFACE, USB_HID_SET_IDLE, 0, interface->number, NULL, 0,
                        OPTIONAL_TIMEOUT);

    j->number = usb_configure_endpoint(d, in) ? joystick_register(&desc) : -1;

    if(j->number < 0)
    {
        kfree(j);
        return false;
    }

    j->instance.detach = hid_detach;
    d->drivers[slot]   = &j->instance;

    usb_listen(d, in->address, in->max_packet ? in->max_packet : 64, hid_report, j);
    klog("usb", "%s: %s, report %u: %u axes, %u hats, %u buttons", d->name, desc.name, h->report_id, h->axis_count,
         h->hat_count, h->button_count);
    return true;
}