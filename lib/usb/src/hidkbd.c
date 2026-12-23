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
 * @file hidkbd.c
 * @brief HID keyboards in the report protocol: keys and LEDs from the report descriptor, reports as boot reports.
 *
 * Written from the USB Device Class Definition for HID 1.11 (appendix B, the boot keyboard, and 6.2.2.5, arrays and
 * variables) and the HID Usage Tables (the Keyboard/Keypad page, 07h, and the LED page, 08h).
 */

#include <base/string.h>

#include <usb/hidjoy.h>
#include <usb/hidkbd.h>

#define PAGE_KEYBOARD   0x07
#define PAGE_LED        0x08
#define USAGE_LEFT_CTRL 0xE0
#define ERROR_ROLL_OVER 0x01

#define FLAG_CONSTANT 0x01
#define FLAG_VARIABLE 0x02

typedef struct
{
    usb_hid_keyboard *k;
    bool              found;  ///< The report of the keys is chosen.
    bool              array_done;
    bool              led_found;
} parse_state;

static bool keyboard_application(uint32_t application)
{ return application == USB_HID_USAGE_KEYBOARD || application == USB_HID_USAGE_KEYPAD; }

static void key_field(const usb_hid_input *input, void *context)
{
    parse_state      *s = context;
    usb_hid_keyboard *k = s->k;

    if((input->flags & FLAG_CONSTANT) || input->usage >> 16 != PAGE_KEYBOARD ||
       !keyboard_application(input->application))
        return;

    if(!s->found)
    {
        s->found     = true;
        k->report_id = input->field.report_id;
    }

    if(input->field.report_id != k->report_id) return;

    uint8_t usage = (uint8_t)input->usage;

    if(!(input->flags & FLAG_VARIABLE))
    {
        // An array: each element a usage, counted from the first element's.
        if(!k->array)
        {
            k->array         = true;
            k->array_offset  = input->field.offset;
            k->array_size    = input->field.size;
            k->array_minimum = input->field.minimum;
            k->array_usage   = (uint16_t)(input->usage & 0xFFFF);
            k->array_count   = 1;
        }
        else if(!s->array_done && input->field.size == k->array_size &&
                input->field.offset == k->array_offset + k->array_count * k->array_size)
            k->array_count++;
        else
            s->array_done = true;

        return;
    }

    if(input->field.size != 1) return;

    if(usage >= USAGE_LEFT_CTRL && usage < USAGE_LEFT_CTRL + 8)
    {
        k->modifiers |= (uint8_t)(1 << (usage - USAGE_LEFT_CTRL));
        k->modifier_offset[usage - USAGE_LEFT_CTRL] = input->field.offset;
        return;
    }

    // A bitmap: runs of one bit a key.
    usb_hid_key_range *last = k->range_count ? &k->ranges[k->range_count - 1] : NULL;

    if(last && last->count < 255 && input->field.offset == last->offset + last->count &&
       usage == (uint8_t)(last->usage + last->count))
        last->count++;
    else if(k->range_count < USB_HID_KEYBOARD_RANGES)
        k->ranges[k->range_count++] = (usb_hid_key_range){.offset = input->field.offset, .usage = usage, .count = 1};
}

static void led_field(const usb_hid_input *input, void *context)
{
    parse_state      *s     = context;
    usb_hid_keyboard *k     = s->k;
    uint32_t          usage = input->usage & 0xFFFF;

    if((input->flags & FLAG_CONSTANT) || input->usage >> 16 != PAGE_LED || !(input->flags & FLAG_VARIABLE) ||
       input->field.size != 1 || usage < 1 || usage > 3 || !keyboard_application(input->application))
        return;

    if(!s->led_found)
    {
        s->led_found     = true;
        k->leds          = true;
        k->led_report_id = input->field.report_id;
    }

    if(input->field.report_id != k->led_report_id) return;

    k->led_bits |= (uint8_t)(1 << (usage - 1));
    k->led_offset[usage - 1] = input->field.offset;
}

static void led_length(const usb_hid_input *input, void *context)
{
    usb_hid_keyboard *k = context;

    if(input->field.report_id != k->led_report_id) return;

    uint32_t end = ((uint32_t)input->field.offset + input->field.size + 7) / 8;

    if(end > k->led_report_length) k->led_report_length = (uint16_t)end;
}

bool usb_hid_parse_keyboard(const uint8_t *descriptor, size_t length, usb_hid_keyboard *out)
{
    parse_state s = {.k = out};

    base_memset(out, 0, sizeof(*out));
    usb_hid_walk_inputs(descriptor, length, key_field, &s, &out->report_ids);

    if(!out->array && !out->range_count)
    {
        base_memset(out, 0, sizeof(*out));
        return false;
    }

    usb_hid_walk_outputs(descriptor, length, led_field, &s, NULL);

    if(out->leds) usb_hid_walk_outputs(descriptor, length, led_length, out, NULL);

    return true;
}

static uint32_t bits(const uint8_t *data, size_t length, uint32_t offset, uint8_t size)
{
    uint32_t value = 0;

    for(uint8_t i = 0; i < size; i++)
    {
        uint32_t bit = offset + i;

        if(bit / 8 >= length) break;

        value |= (uint32_t)(data[bit / 8] >> (bit % 8) & 1) << i;
    }

    return value;
}

static void add_key(uint8_t out[8], int *keys, uint8_t usage)
{
    if(usage == ERROR_ROLL_OVER)
    {
        out[2] = ERROR_ROLL_OVER;
        *keys  = 6;
        return;
    }

    if(usage > ERROR_ROLL_OVER && *keys < 6 && out[2] != ERROR_ROLL_OVER) out[2 + (*keys)++] = usage;
}

bool usb_hid_keyboard_boot(const usb_hid_keyboard *k, const uint8_t *report, size_t length, uint8_t out[8])
{
    if(k->report_ids)
    {
        if(!length || report[0] != k->report_id) return false;

        report++;
        length--;
    }

    base_memset(out, 0, 8);

    for(int i = 0; i < 8; i++)
        if((k->modifiers >> i & 1) && bits(report, length, k->modifier_offset[i], 1)) out[0] |= (uint8_t)(1 << i);

    int keys = 0;

    for(uint8_t i = 0; k->array && i < k->array_count; i++)
    {
        uint32_t raw   = bits(report, length, k->array_offset + (uint32_t)i * k->array_size, k->array_size);
        int64_t  index = (int64_t)raw - k->array_minimum;

        // A value outside the logical range is no key (the null state).
        if(index < 0 || index + k->array_usage > 0xFF) continue;

        uint8_t usage = (uint8_t)(k->array_usage + index);

        if(usage >= USAGE_LEFT_CTRL && usage < USAGE_LEFT_CTRL + 8)
            out[0] |= (uint8_t)(1 << (usage - USAGE_LEFT_CTRL));
        else
            add_key(out, &keys, usage);
    }

    for(uint8_t r = 0; r < k->range_count; r++)
        for(uint8_t i = 0; i < k->ranges[r].count; i++)
            if(bits(report, length, k->ranges[r].offset + (uint32_t)i, 1))
                add_key(out, &keys, (uint8_t)(k->ranges[r].usage + i));

    return true;
}

size_t usb_hid_keyboard_leds(const usb_hid_keyboard *k, uint8_t leds, uint8_t *out, size_t room)
{
    size_t prefix = k->report_ids ? 1 : 0;
    size_t size   = prefix + k->led_report_length;

    if(!k->leds || !k->led_report_length || size > room) return 0;

    base_memset(out, 0, size);

    if(prefix) out[0] = k->led_report_id;

    for(int i = 0; i < 3; i++)
        if((k->led_bits >> i & 1) && (leds >> i & 1))
            out[prefix + k->led_offset[i] / 8] |= (uint8_t)(1 << (k->led_offset[i] % 8));

    return size;
}