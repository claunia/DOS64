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
 * @brief USB joysticks and gamepads: HID's, read from their report descriptors, and Xbox controllers, which speak
 * their own protocols (D349). Both hand their reports to the kernel's joystick interface.
 *
 * The HID driver offers each interface it finds no keyboard on here first; one whose report descriptor has a joystick,
 * game pad or multi-axis application collection is taken, and one without goes on to be a mouse or a tablet. Xbox
 * controllers have vendor-specific interfaces: the Xbox 360 controller's FF/5D/01, which many other gamepads copy, and
 * the Xbox One and Xbox Series controllers' FF/47/D0, interface 0, which speaks GIP and reports only once turned on.
 */

#include <base/format.h>
#include <base/string.h>
#include <usb/hidjoy.h>

#include "arch/cpu.h"
#include "core.h"
#include "core/log.h"
#include "core/work.h"
#include "dev/joystick.h"
#include "mm/kheap.h"
#include "xboxpad.h"

/// Milliseconds to wait for SET_IDLE, which some gamepads do not answer, and for a message to an Xbox controller.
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

// ----- Xbox controllers

typedef struct
{
    usb_driver_instance instance;
    usb_device         *device;
    bool                gip;
    volatile bool       gone;
    int                 number;  ///< The kernel's.
    uint8_t             out;     ///< The interrupt OUT endpoint.
    xbox_pad            pad;
    uint8_t             sequence;  ///< GIP's, for the messages sent.
    volatile bool       sending;   ///< A reply waits in reply[].
    uint8_t             reply[GIP_REPLY_MAX];
    size_t              reply_length;
} xbox;

static void report_pad(xbox *x) { joystick_report(x->number, x->pad.axes, &x->pad.hat, x->pad.buttons); }

/** Sends the reply an interrupt left, outside it. */
static void send_reply(void *argument)
{
    xbox *x = argument;

    if(!x->gone) usb_transfer(x->device, x->out, x->reply, (uint32_t)x->reply_length, OPTIONAL_TIMEOUT);

    x->sending = false;
}

static void xbox_report(void *context, const uint8_t *data, uint32_t length)
{
    xbox *x = context;

    if(x->gone) return;

    if(!x->gip)
    {
        if(xbox360_decode(data, length, &x->pad)) report_pad(x);

        return;
    }

    uint8_t reply[GIP_REPLY_MAX];
    size_t  reply_length;

    if(gip_packet(data, length, &x->pad, &x->sequence, reply, &reply_length)) report_pad(x);

    // One reply at a time: a controller asks again for what it is not answered.
    if(reply_length && !x->sending)
    {
        base_memcpy(x->reply, reply, reply_length);
        x->reply_length = reply_length;
        x->sending      = true;

        if(!work_defer(send_reply, x)) x->sending = false;
    }
}

static void free_xbox(void *argument) { kfree(argument); }

static void xbox_detach(usb_driver_instance *instance)
{
    xbox *x = (xbox *)instance;

    x->gone = true;
    joystick_unregister(x->number);

    // After any reply queued before.
    if(!work_defer(free_xbox, x)) klog("usb", "%s: Xbox controller's memory kept", x->device->name);
}

bool usb_xbox_probe(usb_device *d, const usb_interface *interface)
{
    bool x360 = interface->interface_class == 0xFF && interface->subclass == 0x5D && interface->protocol == 0x01;
    bool gip  = interface->interface_class == 0xFF && interface->subclass == 0x47 && interface->protocol == 0xD0 &&
                interface->number == 0;

    if(!x360 && !gip) return false;

    const usb_endpoint *in = NULL, *out = NULL;

    for(int i = 0; i < interface->endpoint_count; i++)
    {
        const usb_endpoint *e = &interface->endpoints[i];

        if(e->type != USB_ENDPOINT_INTERRUPT) continue;

        if(e->address & 0x80)
        {
            if(!in) in = e;
        }
        else if(!out)
            out = e;
    }

    int slot;

    for(slot = 0; slot < 8 && d->drivers[slot]; slot++) {}

    xbox *x = in && out && slot < 8 ? kzalloc(sizeof(*x)) : NULL;

    if(!x || !usb_configure_endpoint(d, in) || !usb_configure_endpoint(d, out))
    {
        kfree(x);
        return false;
    }

    x->instance.detach = xbox_detach;
    x->device          = d;
    x->gip             = gip;
    x->out             = out->address;
    x->sequence        = 1;
    x->pad.hat         = XBOX_HAT_CENTERED;

    // The sticks rest near their centre, not at it: a dead zone of an eighth of their travel, until JOYSTICK
    // calibrates them. The triggers rest at their least.
    int32_t              trigger = gip ? 1023 : 255;
    joystick_description desc    = {
        .kind         = gip ? DOS64_JOYSTICK_XBOXONE : DOS64_JOYSTICK_XBOX360,
        .vendor       = d->descriptor.vendor,
        .product      = d->descriptor.product,
        .axis_count   = XBOX_AXES,
        .hat_count    = 1,
        .button_count = XBOX_BUTTONS,
        .axes         = {DOS64_JOYSTICK_AXIS_X, DOS64_JOYSTICK_AXIS_Y, DOS64_JOYSTICK_AXIS_RX, DOS64_JOYSTICK_AXIS_RY,
                         DOS64_JOYSTICK_AXIS_LEFT_TRIGGER, DOS64_JOYSTICK_AXIS_RIGHT_TRIGGER}
    };

    for(int i = 0; i < 4; i++) desc.calibration[i] = (dos64_joystick_axis_calibration){-32768, 0, 32767, 4096, 0};
    for(int i = 4; i < 6; i++) desc.calibration[i] = (dos64_joystick_axis_calibration){0, 0, trigger, 0, 0};

    product_name(d, desc.name, sizeof(desc.name), gip ? "Xbox One controller" : "Xbox 360 controller");

    x->number = joystick_register(&desc);

    if(x->number < 0)
    {
        kfree(x);
        return false;
    }

    d->drivers[slot] = &x->instance;
    usb_listen(d, in->address, in->max_packet ? in->max_packet : 32, xbox_report, x);

    // An Xbox 360 controller lights its ring for player 1; a GIP controller is turned on, and reports from then on.
    uint8_t message[5];
    size_t  length = gip ? gip_power_on(x->sequence++, message) : xbox360_led(1, message);

    if(usb_transfer(d, x->out, message, (uint32_t)length, OPTIONAL_TIMEOUT) < 0)
        klog("usb", "%s: the controller took no %s", d->name, gip ? "power on" : "LED message");

    klog("usb", "%s: %s, %s", d->name, desc.name, gip ? "GIP" : "Xbox 360 protocol");
    return true;
}