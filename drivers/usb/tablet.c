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
 * @file tablet.c
 * @brief USB graphics tablets (D350): HID digitizers' pens, and Wacom's tablets that speak their own protocol.
 *
 * The HID driver offers each HID interface here before it takes it as a mouse. A report descriptor with a pen
 * (lib/usb's pen.c) makes the interface a tablet: its pen's reports go to the kernel's pens (dev/pen.c), which move the
 * pointer and keep their pressure and tilt for programs, and its other reports, a mouse's that some tablets have beside
 * their pen, go to the mouse as the HID driver's would. Wacom's PenPartner is told to leave the boot mouse's reports
 * for Wacom's own, with SET_REPORT of feature report 2.
 */

#include <base/format.h>
#include <usb/pen.h>

#include "core.h"
#include "core/log.h"
#include "dev/mouse.h"
#include "dev/pen.h"
#include "mm/kheap.h"

#define OPTIONAL_TIMEOUT 250  ///< Milliseconds to wait for SET_IDLE and SET_PROTOCOL, which some devices never answer.
#define MODE_TIMEOUT     500  ///< And for Wacom's mode.
#define MODE_TRIES       3

/// The tablets that speak Wacom's own protocol in place of HID's digitizers.
static const struct
{
    uint16_t    vendor, product;
    const char *name;
} wacom_tablets[] = {
    {0x056A, 0x0000, "Wacom PenPartner"},
};

typedef struct
{
    usb_driver_instance instance;
    bool                wacom;       ///< Wacom's PenPartner protocol; otherwise a HID digitizer.
    bool                proximity;   ///< A PenPartner has sent its proximity bit.
    bool                pointer_ok;  ///< The descriptor has a mouse beside the pen.
    usb_hid_pen         pen;
    usb_hid_pointer     pointer;
    int                 mouse, tablet;
    uint8_t             logged;  ///< Reports written to the log so far.
    char                name[24];
} tablet;

/** The kernel's pen report of a decoded one. */
static void hand_over(tablet *t, const usb_pen_sample *s)
{
    pen_sample p = {.x            = s->x,
                    .y            = s->y,
                    .x_max        = s->x_range,
                    .y_max        = s->y_range,
                    .pressure     = s->pressure,
                    .pressure_max = s->pressure_range,
                    .tilt_x       = s->tilt_x,
                    .tilt_y       = s->tilt_y,
                    .flags        = (s->in_range ? DOS64_PEN_IN_RANGE : 0) | (s->tip ? DOS64_PEN_TIP : 0) |
                                    (s->barrel ? DOS64_PEN_BARREL : 0) | (s->barrel2 ? DOS64_PEN_BARREL2 : 0) |
                                    (s->eraser ? DOS64_PEN_ERASER : 0) | (s->has_tilt ? DOS64_PEN_HAS_TILT : 0)};

    pen_report(t->tablet, &p);
}

static void report(void *context, const uint8_t *data, uint32_t length)
{
    tablet        *t = context;
    usb_pen_sample s;

    // The first reports go to the log, raw: a tablet that does not draw shows what it sends.
    if(t->logged < 3)
    {
        char   text[3 * 16 + 1];
        size_t used = 0;

        for(uint32_t i = 0; i < length && i < 16; i++)
            used += (size_t)base_snprintf(text + used, sizeof(text) - used, " %02x", data[i]);

        text[used] = '\0';
        klog("usb", "%s: report of %u bytes:%s", t->name, length, text);
        t->logged++;
    }

    if(t->wacom ? usb_wacom_decode_penpartner(data, length, &t->proximity, &s)
                : usb_hid_decode_pen(&t->pen, data, length, &s))
    {
        hand_over(t, &s);
        return;
    }

    usb_hid_pointer_report r;

    if(!t->pointer_ok || !usb_hid_decode_pointer(&t->pointer, data, length, &r)) return;

    // HID's wheel turns away from the user; the kernel's steps count towards them.
    if(r.absolute)
        mouse_report_absolute(t->mouse, (uint32_t)r.x, (uint32_t)(t->pointer.x.maximum - t->pointer.x.minimum),
                              (uint32_t)r.y, (uint32_t)(t->pointer.y.maximum - t->pointer.y.minimum), -r.wheel,
                              r.buttons & 0x1F);
    else
        mouse_report(t->mouse, r.x, r.y, -r.wheel, r.buttons & 0x1F);
}

static void detach(usb_driver_instance *instance)
{
    tablet *t = (tablet *)instance;

    pen_unregister(t->tablet);
    mouse_unregister(t->mouse);
    kfree(t);
}

/** The HID digitizer's pens, from its report descriptor; false when it has none. */
static bool read_pens(usb_device *d, const usb_interface *interface, tablet *t)
{
    if(!interface->report_length) return false;

    uint8_t *descriptor = kmalloc(interface->report_length);
    bool     pens       = false;

    if(descriptor &&
       usb_control(d, USB_TYPE_IN | USB_TYPE_INTERFACE, USB_REQUEST_GET_DESCRIPTOR, USB_DESCRIPTOR_REPORT << 8,
                   interface->number, descriptor, interface->report_length) == interface->report_length)
    {
        pens = usb_hid_parse_pen(descriptor, interface->report_length, &t->pen);

        // A mouse beside the pen, in a report of its own.
        if(pens && usb_hid_parse_pointer(descriptor, interface->report_length, &t->pointer))
        {
            t->pointer_ok = true;

            for(unsigned i = 0; i < t->pen.count; i++)
                if(t->pen.reports[i].report_id == t->pointer.x.report_id) t->pointer_ok = false;
        }
    }

    kfree(descriptor);
    return pens;
}

/** Tells a Wacom tablet to speak Wacom's protocol. */
static bool wacom_mode(usb_device *d, const usb_interface *interface)
{
    uint8_t mode[2] = {USB_WACOM_MODE_REPORT, USB_WACOM_MODE_WACOM};

    for(int i = 0; i < MODE_TRIES; i++)
        if(usb_control_timeout(d, USB_TYPE_CLASS | USB_TYPE_INTERFACE, USB_HID_SET_REPORT,
                               3 << 8 | USB_WACOM_MODE_REPORT, interface->number, mode, sizeof(mode),
                               MODE_TIMEOUT) >= 0)
            return true;

    return false;
}

bool usb_tablet_probe(usb_device *d, const usb_interface *interface, const usb_endpoint *in)
{
    const char *wacom = NULL;

    for(size_t i = 0; i < sizeof(wacom_tablets) / sizeof(wacom_tablets[0]); i++)
        if(d->descriptor.vendor == wacom_tablets[i].vendor && d->descriptor.product == wacom_tablets[i].product)
            wacom = wacom_tablets[i].name;

    tablet *t = kzalloc(sizeof(*t));
    int     slot;

    for(slot = 0; slot < 8 && d->drivers[slot]; slot++) {}

    if(!t || slot == 8 || (!wacom && !read_pens(d, interface, t)))
    {
        kfree(t);
        return false;
    }

    t->wacom = wacom != NULL;

    if(t->wacom && !wacom_mode(d, interface))
    {
        klog("usb", "%s: %s does not take Wacom's mode", d->name, wacom);
        kfree(t);
        return false;
    }

    // Report protocol, for a tablet that says it is a boot mouse, and its reports only when they change.
    if(!t->wacom && interface->subclass == 1 && interface->protocol == 2)
        usb_control_timeout(d, USB_TYPE_CLASS | USB_TYPE_INTERFACE, USB_HID_SET_PROTOCOL, 1, interface->number, NULL, 0,
                            OPTIONAL_TIMEOUT);

    usb_control_timeout(d, USB_TYPE_CLASS | USB_TYPE_INTERFACE, USB_HID_SET_IDLE, 0, interface->number, NULL, 0,
                        OPTIONAL_TIMEOUT);

    base_snprintf(t->name, sizeof(t->name), "USB pen %s", d->name);
    t->mouse  = usb_configure_endpoint(d, in) ? mouse_register(t->name, DOS64_MOUSE_USB, 0, 3, false) : -1;
    t->tablet = t->mouse >= 0 ? pen_register(t->mouse) : -1;

    if(t->tablet < 0)
    {
        mouse_unregister(t->mouse);
        kfree(t);
        return false;
    }

    t->instance.detach = detach;
    d->drivers[slot]   = &t->instance;

    usb_listen(d, in->address, in->max_packet ? in->max_packet : 8, report, t);

    if(t->wacom)
        klog("usb", "%s: tablet, %s, in Wacom's mode", d->name, wacom);
    else
    {
        const usb_hid_pen_layout *l = &t->pen.reports[0];

        klog("usb", "%s: tablet, report %u: X to %d, Y to %d, pressure to %d, %s tilt%s", d->name, l->report_id,
             l->x.maximum, l->y.maximum, l->pressure.present ? l->pressure.maximum : 0,
             l->tilt_x.present ? "with" : "no", t->pointer_ok ? ", and a mouse" : "");
    }

    return true;
}