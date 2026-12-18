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
 * @brief USB HID: keyboard usages and boot reports, and pointer report descriptors.
 */

#include <base/string.h>

#include <kbd/scancode.h>
#include <usb/hid.h>

// Keyboard usages 0x04 to 0x8B, as set 1 key codes.
// clang-format off
static const uint8_t usages[0x8C] = {
    [0x04] = 0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32, 0x31, 0x18, 0x19, 0x10,
    0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C,
    [0x1E] = 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,
    [0x28] = KEY_ENTER, KEY_ESCAPE, KEY_BACKSPACE, KEY_TAB, KEY_SPACE, 0x0C, 0x0D, 0x1A, 0x1B, 0x2B, 0x2B, 0x27, 0x28,
    0x29, 0x33, 0x34, 0x35, KEY_CAPS_LOCK,
    [0x3A] = 0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40, 0x41, 0x42, 0x43, 0x44, KEY_F11, KEY_F12,
    [0x46] = KEY_PRINT_SCREEN, KEY_SCROLL_LOCK, KEY_PAUSE, KEY_INSERT, KEY_HOME, KEY_PAGE_UP, KEY_DELETE, KEY_END,
    KEY_PAGE_DOWN, KEY_RIGHT, KEY_LEFT, KEY_DOWN, KEY_UP,
    [0x53] = KEY_NUM_LOCK, KEY_KEYPAD_SLASH, 0x37, KEY_KEYPAD_MINUS, KEY_KEYPAD_PLUS, KEY_KEYPAD_ENTER, KEY_KEYPAD_1,
    KEY_KEYPAD_2, KEY_KEYPAD_3, KEY_KEYPAD_4, KEY_KEYPAD_5, KEY_KEYPAD_6, KEY_KEYPAD_7, KEY_KEYPAD_8, KEY_KEYPAD_9,
    KEY_KEYPAD_0, KEY_KEYPAD_PERIOD,
    [0x64] = KEY_102ND, KEY_MENU,
    [0x68] = 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x6B, 0x6C, 0x6D, 0x6E, 0x76,
    [0x85] = KEY_KEYPAD_ABNT,
    [0x87] = KEY_RO, KEY_HIRAGANA, KEY_YEN, KEY_HENKAN, KEY_MUHENKAN,
};
// clang-format on

/// The modifier byte's bits, as keys.
static const uint8_t modifier_keys[8] = {KEY_LEFT_CTRL,  KEY_LEFT_SHIFT,  KEY_LEFT_ALT,  KEY_LEFT_WINDOWS,
                                         KEY_RIGHT_CTRL, KEY_RIGHT_SHIFT, KEY_RIGHT_ALT, KEY_RIGHT_WINDOWS};

#define ERROR_ROLL_OVER 0x01
#define USAGE_PAUSE     0x48
#define USAGE_PRINT     0x46

uint8_t usb_hid_key(uint8_t usage, uint8_t modifiers)
{
    if(usage == USAGE_PAUSE && (modifiers & 0x11)) return KEY_BREAK;
    if(usage == USAGE_PRINT && (modifiers & 0x44)) return KEY_SYSRQ;

    return usage < sizeof(usages) ? usages[usage] : 0;
}

static bool contains(const uint8_t report[8], uint8_t usage)
{
    for(int i = 2; i < 8; i++)
        if(report[i] == usage) return true;

    return false;
}

void usb_hid_keyboard_changes(const uint8_t before[8], const uint8_t now[8], usb_hid_key_callback callback,
                              void *context)
{
    if(now[2] == ERROR_ROLL_OVER) return;

    for(int i = 0; i < 8; i++)
        if((before[0] >> i & 1) && !(now[0] >> i & 1)) callback(modifier_keys[i], true, context);

    for(int i = 2; i < 8; i++)
        if(before[i] > ERROR_ROLL_OVER && !contains(now, before[i]))
        {
            uint8_t key = usb_hid_key(before[i], before[0]);

            if(key) callback(key, true, context);
        }

    for(int i = 0; i < 8; i++)
        if(!(before[0] >> i & 1) && (now[0] >> i & 1)) callback(modifier_keys[i], false, context);

    for(int i = 2; i < 8; i++)
        if(now[i] > ERROR_ROLL_OVER && (before[2] == ERROR_ROLL_OVER || !contains(before, now[i])))
        {
            uint8_t key = usb_hid_key(now[i], now[0]);

            if(key) callback(key, false, context);
        }
}

// ----- Report descriptors

/// Item tags (with their type bits).
#define MAIN_INPUT      0x80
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

#define PAGE_DESKTOP  0x01
#define PAGE_BUTTON   0x09
#define PAGE_CONSUMER 0x0C
#define USAGE_X       0x30
#define USAGE_Y       0x31
#define USAGE_WHEEL   0x38
#define USAGE_AC_PAN  0x238

typedef struct
{
    uint32_t page;
    int32_t  minimum, maximum;
    uint32_t size, count, id;
} globals;

bool usb_hid_parse_pointer(const uint8_t *d, size_t length, usb_hid_pointer *out)
{
    globals  g     = {0}, stack[4];
    unsigned depth = 0;
    uint32_t local_usages[16], usage_min = 0, usage_max = 0, usage_count = 0;
    bool     has_range    = false;
    uint32_t offsets[256] = {0};  // Bits of each report ID so far.

    base_memset(out, 0, sizeof(*out));

    for(size_t at = 0; at < length;)
    {
        uint8_t prefix = d[at];

        // Long items carry nothing a pointer needs.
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

        // Signed for the logical range.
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
                g.maximum = bytes && g.minimum >= 0 ? (int32_t)value : svalue;
                break;
            case GLOBAL_SIZE:
                g.size = value;
                break;
            case GLOBAL_COUNT:
                g.count = value;
                break;
            case GLOBAL_ID:
                g.id            = value & 0xFF;
                out->report_ids = true;
                break;
            case GLOBAL_PUSH:
                if(depth < 4) stack[depth++] = g;
                break;
            case GLOBAL_POP:
                if(depth) g = stack[--depth];
                break;
            case LOCAL_USAGE:
                if(usage_count < 16) local_usages[usage_count++] = bytes == 4 ? value : (g.page << 16 | value);
                break;
            case LOCAL_USAGE_MIN:
                usage_min = bytes == 4 ? value : (g.page << 16 | value);
                has_range = true;
                break;
            case LOCAL_USAGE_MAX:
                usage_max = bytes == 4 ? value : (g.page << 16 | value);
                has_range = true;
                break;
            case MAIN_INPUT:
            {
                bool      constant = value & 1, relative = value & 4;
                uint32_t *offset = &offsets[g.id & 0xFF];

                for(uint32_t i = 0; i < g.count; i++)
                {
                    uint32_t usage = 0;

                    if(constant)
                        usage = 0;
                    else if(i < usage_count)
                        usage = local_usages[i];
                    else if(has_range && usage_min + (i - usage_count) <= usage_max)
                        usage = usage_min + (i - usage_count);
                    else if(usage_count)
                        usage = local_usages[usage_count - 1];

                    usb_hid_field  field = {.present   = true,
                                            .report_id = (uint8_t)g.id,
                                            .offset    = (uint16_t)*offset,
                                            .size      = (uint8_t)g.size,
                                            .relative  = relative,
                                            .minimum   = g.minimum,
                                            .maximum   = g.maximum};
                    usb_hid_field *slot  = NULL;

                    if(usage == (PAGE_DESKTOP << 16 | USAGE_X))
                        slot = &out->x;
                    else if(usage == (PAGE_DESKTOP << 16 | USAGE_Y))
                        slot = &out->y;
                    else if(usage == (PAGE_DESKTOP << 16 | USAGE_WHEEL))
                        slot = &out->wheel;
                    else if(usage == ((uint32_t)PAGE_CONSUMER << 16 | USAGE_AC_PAN))
                        slot = &out->pan;
                    else if((usage >> 16) == PAGE_BUTTON && (usage & 0xFFFF) == 1)
                        slot = &out->buttons;

                    if(slot && !slot->present) *slot = field;

                    // Buttons after the first, as long as they are the same report's next bits.
                    if((usage >> 16) == PAGE_BUTTON && out->buttons.present &&
                       out->buttons.report_id == field.report_id &&
                       field.offset == out->buttons.offset + out->button_count * out->buttons.size &&
                       (usage & 0xFFFF) == out->button_count + 1u)
                        out->button_count++;

                    *offset += g.size;
                }

                usage_count = 0;
                has_range   = false;
                break;
            }
            case MAIN_COLLECTION:
            case MAIN_END:
            case 0x90:  // Output.
            case 0xB0:  // Feature.
                usage_count = 0;
                has_range   = false;
                break;
            default:
                break;
        }

        at += 1 + bytes;
    }

    return out->x.present && out->y.present;
}

/** A field's value from a report's bits (after the ID), sign-extended when its range is signed. */
static int32_t field_value(const usb_hid_field *f, const uint8_t *data, size_t length)
{
    uint32_t value = 0;

    for(unsigned i = 0; i < f->size && i < 32; i++)
    {
        unsigned bit = f->offset + i;

        if(bit / 8 >= length) break;
        if(data[bit / 8] >> (bit % 8) & 1) value |= 1U << i;
    }

    if(f->minimum < 0 && f->size < 32 && (value >> (f->size - 1) & 1)) value |= ~0U << f->size;

    return (int32_t)value;
}

bool usb_hid_decode_pointer(const usb_hid_pointer *p, const uint8_t *report, size_t length, usb_hid_pointer_report *out)
{
    base_memset(out, 0, sizeof(*out));

    if(p->report_ids)
    {
        if(!length || report[0] != p->x.report_id) return false;

        report++;
        length--;
    }

    out->absolute = !p->x.relative;
    out->x        = field_value(&p->x, report, length) - (out->absolute ? p->x.minimum : 0);
    out->y        = field_value(&p->y, report, length) - (out->absolute ? p->y.minimum : 0);

    if(p->wheel.present && p->wheel.report_id == p->x.report_id) out->wheel = field_value(&p->wheel, report, length);
    if(p->pan.present && p->pan.report_id == p->x.report_id) out->pan = field_value(&p->pan, report, length);

    for(unsigned i = 0; i < p->button_count && p->buttons.present; i++)
    {
        usb_hid_field one = p->buttons;

        one.offset  = (uint16_t)(p->buttons.offset + i * p->buttons.size);
        one.minimum = 0;

        if(field_value(&one, report, length)) out->buttons |= 1U << i;
    }

    return true;
}