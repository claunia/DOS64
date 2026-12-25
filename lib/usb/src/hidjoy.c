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
 * @file hidjoy.c
 * @brief USB HID: a report descriptor's input fields walked one by one, and joysticks and gamepads read from them.
 *
 * Written from the USB Device Class Definition for HID 1.11 (the items) and the HID Usage Tables (the usages).
 */

#include <base/string.h>

#include <usb/hidjoy.h>

/// Item tags, with their type bits.
#define MAIN_INPUT      0x80
#define MAIN_OUTPUT     0x90
#define MAIN_FEATURE    0xB0
#define MAIN_COLLECTION 0xA0
#define MAIN_END        0xC0
#define GLOBAL_PAGE     0x04
#define GLOBAL_MINIMUM  0x14
#define GLOBAL_MAXIMUM  0x24
#define GLOBAL_SIZE     0x74
#define GLOBAL_ID       0x84
#define GLOBAL_COUNT    0x94
#define GLOBAL_PUSH     0xA4
#define GLOBAL_POP      0xB4
#define LOCAL_USAGE     0x08
#define LOCAL_USAGE_MIN 0x18
#define LOCAL_USAGE_MAX 0x28

#define COLLECTION_APPLICATION 1
#define LOCAL_USAGES           32  ///< Usages a main item takes one by one; more repeat the last.
#define STACK_DEPTH            4

typedef struct
{
    uint32_t page;
    int32_t  minimum, maximum;
    uint32_t size, count, id;
} globals;

/** Walks the main items of tag @p wanted (Input, Output or Feature), one field at a time. */
static void walk(const uint8_t *d, size_t length, uint8_t wanted, usb_hid_input_callback callback, void *context,
                 bool *report_ids)
{
    globals  g     = {0}, stack[STACK_DEPTH];
    unsigned depth = 0, nesting              = 0;
    uint32_t usages[LOCAL_USAGES], usage_min = 0, usage_max = 0, usage_count = 0, application = 0;
    bool     has_range    = false;
    uint32_t offsets[256] = {0};  // Bits of each report ID so far.

    if(report_ids) *report_ids = false;

    for(size_t at = 0; at < length;)
    {
        uint8_t prefix = d[at];

        // Long items are reserved for vendors' uses; none describes an input field.
        if(prefix == 0xFE)
        {
            if(at + 1 >= length) break;

            at += 3 + d[at + 1];
            continue;
        }

        unsigned bytes = (prefix & 3) == 3 ? 4 : prefix & 3;

        if(at + 1 + bytes > length) break;

        uint32_t value = 0;

        for(unsigned i = 0; i < bytes; i++) value |= (uint32_t)d[at + 1 + i] << (8 * i);

        int32_t svalue = bytes == 1 ? (int8_t)value : bytes == 2 ? (int16_t)value : (int32_t)value;

        switch(prefix & 0xFC)
        {
            case GLOBAL_PAGE:
                g.page = value;
                break;
            case GLOBAL_MINIMUM:
                g.minimum = svalue;
                break;
            case GLOBAL_MAXIMUM:
                // A maximum whose top bit is set is unsigned when the minimum is not negative: 0x25 0xFF is 255.
                g.maximum = g.minimum >= 0 ? (int32_t)value : svalue;
                break;
            case GLOBAL_SIZE:
                g.size = value;
                break;
            case GLOBAL_COUNT:
                g.count = value;
                break;
            case GLOBAL_ID:
                g.id = value & 0xFF;
                if(report_ids) *report_ids = true;
                break;
            case GLOBAL_PUSH:
                if(depth < STACK_DEPTH) stack[depth++] = g;
                break;
            case GLOBAL_POP:
                if(depth) g = stack[--depth];
                break;
            case LOCAL_USAGE:
                if(usage_count < LOCAL_USAGES)
                    usages[usage_count++] = bytes == 4 ? value : USB_HID_USAGE(g.page, value);
                break;
            case LOCAL_USAGE_MIN:
                usage_min = bytes == 4 ? value : USB_HID_USAGE(g.page, value);
                has_range = true;
                break;
            case LOCAL_USAGE_MAX:
                usage_max = bytes == 4 ? value : USB_HID_USAGE(g.page, value);
                has_range = true;
                break;
            case MAIN_INPUT:
            case MAIN_OUTPUT:
            case MAIN_FEATURE:
            {
                if((prefix & 0xFC) != wanted)
                {
                    usage_count = 0;
                    has_range   = false;
                    break;
                }

                bool      constant = value & 1;
                uint32_t *offset   = &offsets[g.id & 0xFF];

                for(uint32_t i = 0; i < g.count; i++)
                {
                    uint32_t usage = 0;

                    if(constant)
                        usage = 0;
                    else if(i < usage_count)
                        usage = usages[i];
                    else if(has_range && usage_min + (i - usage_count) <= usage_max)
                        usage = usage_min + (i - usage_count);
                    else if(usage_count)
                        usage = usages[usage_count - 1];
                    else if(has_range)
                        usage = usage_max;

                    usb_hid_input input = {
                        .usage       = usage,
                        .application = application,
                        .flags       = value,
                        .field       = {.present   = true,
                                        .report_id = (uint8_t)g.id,
                                        .offset    = (uint16_t)*offset,
                                        .size      = (uint8_t)(g.size > 32 ? 32 : g.size),
                                        .relative  = (value & 4) != 0,
                                        .minimum   = g.minimum,
                                        .maximum   = g.maximum}
                    };

                    if(g.size && g.size <= 32) callback(&input, context);

                    *offset += g.size;
                }

                usage_count = 0;
                has_range   = false;
                break;
            }
            case MAIN_COLLECTION:
                if(!nesting++ && (value & 0xFF) == COLLECTION_APPLICATION)
                    application = usage_count ? usages[0] : has_range ? usage_min : 0;

                usage_count = 0;
                has_range   = false;
                break;
            case MAIN_END:
                if(nesting && !--nesting) application = 0;

                usage_count = 0;
                has_range   = false;
                break;
            default:
                break;
        }

        at += 1 + bytes;
    }
}

void usb_hid_walk_inputs(const uint8_t *d, size_t length, usb_hid_input_callback callback, void *context,
                         bool *report_ids)
{ walk(d, length, MAIN_INPUT, callback, context, report_ids); }

void usb_hid_walk_outputs(const uint8_t *d, size_t length, usb_hid_input_callback callback, void *context,
                          bool *report_ids)
{ walk(d, length, MAIN_OUTPUT, callback, context, report_ids); }

int32_t usb_hid_field_value(const usb_hid_field *f, const uint8_t *data, size_t length)
{
    uint32_t value = 0;

    for(unsigned i = 0; i < f->size && i < 32; i++)
    {
        unsigned bit = f->offset + i;

        if(bit / 8 >= length) break;
        if(data[bit / 8] >> (bit % 8) & 1) value |= 1U << i;
    }

    if(f->minimum < 0 && f->size && f->size < 32 && (value >> (f->size - 1) & 1)) value |= ~0U << f->size;

    return (int32_t)value;
}

// ----- Joysticks and gamepads

static bool is_axis(uint32_t usage)
{
    if(usage >= USB_HID_USAGE(0x01, 0x30) && usage <= USB_HID_USAGE(0x01, 0x38)) return true;

    return usage == USB_HID_USAGE_RUDDER || usage == USB_HID_USAGE_THROTTLE || usage == USB_HID_USAGE_ACCELERATOR ||
           usage == USB_HID_USAGE_BRAKE || usage == USB_HID_USAGE_STEERING;
}

static bool is_joystick(uint32_t application)
{
    return application == USB_HID_USAGE_JOYSTICK || application == USB_HID_USAGE_GAMEPAD ||
           application == USB_HID_USAGE_MULTI_AXIS;
}

static void joystick_field(const usb_hid_input *in, void *context)
{
    usb_hid_joystick *j     = context;
    uint32_t          usage = in->usage;
    bool              axis = is_axis(usage), hat = usage == USB_HID_USAGE_HAT;
    bool button = usage >> 16 == 0x09 && (usage & 0xFFFF) >= 1 && (usage & 0xFFFF) <= USB_HID_JOYSTICK_BUTTONS;

    // Only variable fields: arrays of buttons are left out, as no gamepad seen has them.
    if(!is_joystick(in->application) || !(in->flags & 2) || (!axis && !hat && !button)) return;

    // The first report with a field of the joystick's is the one that is read.
    if(!j->application)
    {
        j->application = in->application;
        j->report_id   = in->field.report_id;
    }

    if(in->field.report_id != j->report_id) return;

    if(axis)
    {
        for(unsigned i = 0; i < j->axis_count; i++)
            if(j->axis_usages[i] == usage) return;

        if(j->axis_count < USB_HID_JOYSTICK_AXES)
        {
            j->axis_usages[j->axis_count] = usage;
            j->axes[j->axis_count++]      = in->field;
        }
    }
    else if(hat)
    {
        if(j->hat_count < USB_HID_JOYSTICK_HATS) j->hats[j->hat_count++] = in->field;
    }
    else
    {
        unsigned n = (usage & 0xFFFF) - 1;

        if(!j->buttons[n].present)
        {
            j->buttons[n] = in->field;

            if(n + 1 > j->button_count) j->button_count = (uint8_t)(n + 1);
        }
    }
}

bool usb_hid_parse_joystick(const uint8_t *descriptor, size_t length, usb_hid_joystick *out)
{
    base_memset(out, 0, sizeof(*out));
    usb_hid_walk_inputs(descriptor, length, joystick_field, out, &out->report_ids);

    return out->application && (out->axis_count || out->button_count);
}

/** A hat switch's direction: 8 positions from up clockwise, or 4 (up, right, down, left); centred outside them. */
static uint8_t hat_direction(const usb_hid_field *f, int32_t value)
{
    int32_t positions = f->maximum - f->minimum + 1;

    if(value < f->minimum || value > f->maximum) return USB_HID_HAT_CENTERED;

    if(positions == 8) return (uint8_t)(value - f->minimum);
    if(positions == 4) return (uint8_t)((value - f->minimum) * 2);

    return USB_HID_HAT_CENTERED;
}

bool usb_hid_decode_joystick(const usb_hid_joystick *j, const uint8_t *report, size_t length,
                             usb_hid_joystick_report *out)
{
    base_memset(out, 0, sizeof(*out));
    base_memset(out->hats, USB_HID_HAT_CENTERED, sizeof(out->hats));

    if(j->report_ids)
    {
        if(!length || report[0] != j->report_id) return false;

        report++;
        length--;
    }

    for(unsigned i = 0; i < j->axis_count; i++) out->axes[i] = usb_hid_field_value(&j->axes[i], report, length);

    for(unsigned i = 0; i < j->hat_count; i++)
        out->hats[i] = hat_direction(&j->hats[i], usb_hid_field_value(&j->hats[i], report, length));

    for(unsigned i = 0; i < j->button_count; i++)
    {
        usb_hid_field one = j->buttons[i];

        one.minimum = 0;

        if(one.present && usb_hid_field_value(&one, report, length)) out->buttons |= 1U << i;
    }

    return true;
}

typedef struct
{
    uint32_t usage;
    bool     found;
} application_search;

static void application_field(const usb_hid_input *input, void *context)
{
    application_search *search = context;

    if(input->application == search->usage) search->found = true;
}

bool usb_hid_has_application(const uint8_t *descriptor, size_t length, uint32_t usage)
{
    application_search search = {usage, false};

    usb_hid_walk_inputs(descriptor, length, application_field, &search, NULL);

    return search.found;
}

static void battery_field(const usb_hid_input *input, void *context)
{
    usb_hid_battery *out = context;

    if(input->usage == USB_HID_USAGE_BATTERY_STRENGTH && !out->field.present && input->field.size)
        out->field = input->field;
}

bool usb_hid_parse_battery(const uint8_t *descriptor, size_t length, usb_hid_battery *out)
{
    base_memset(out, 0, sizeof(*out));
    usb_hid_walk_inputs(descriptor, length, battery_field, out, &out->report_ids);

    return out->field.present;
}

int usb_hid_decode_battery(const usb_hid_battery *battery, const uint8_t *report, size_t length)
{
    const usb_hid_field *f = &battery->field;

    if(!f->present) return -1;

    if(battery->report_ids)
    {
        if(!length || report[0] != f->report_id) return -1;

        report++;
        length--;
    }

    // The report must hold the field's bits.
    if((size_t)f->offset + f->size > length * 8) return -1;

    int64_t value = usb_hid_field_value(f, report, length);
    int64_t low = f->minimum, high = f->maximum;

    // A descriptor with no logical range is read as percent.
    if(high <= low)
    {
        low  = 0;
        high = 100;
    }

    if(value < low || value > high) return -1;

    return (int)(((value - low) * 100 + (high - low) / 2) / (high - low));
}