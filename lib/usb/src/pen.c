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
 * @file pen.c
 * @brief Graphics tablets' pens: HID digitizers' report descriptors and reports, and Wacom's PenPartner packets.
 *
 * The digitizers' usages are from USB's HID Usage Tables. The PenPartner's packet was learnt from QEMU's emulation of
 * it and from what Linux's wacom driver says of the tablet, whose code is not used.
 */

#include <base/string.h>

#include <usb/pen.h>

/// Item tags (with their type bits).
#define MAIN_INPUT       0x80
#define MAIN_OUTPUT      0x90
#define MAIN_FEATURE     0xB0
#define MAIN_COLLECTION  0xA0
#define MAIN_END         0xC0
#define GLOBAL_PAGE      0x04
#define GLOBAL_MINIMUM   0x14
#define GLOBAL_MAXIMUM   0x24
#define GLOBAL_PHYS_MIN  0x34
#define GLOBAL_PHYS_MAX  0x44
#define GLOBAL_EXPONENT  0x54
#define GLOBAL_UNIT      0x64
#define GLOBAL_SIZE      0x74
#define GLOBAL_ID        0x84
#define GLOBAL_COUNT     0x94
#define GLOBAL_PUSH      0xA4
#define GLOBAL_POP       0xB4
#define LOCAL_USAGE      0x08
#define LOCAL_USAGE_MIN  0x18
#define LOCAL_USAGE_MAX  0x28
#define COLLECTION_DEPTH 8
#define LOCAL_USAGES     16
#define UNIT_DEGREES     0x14  ///< English rotation: degrees.
#define DESKTOP(usage)   (0x00010000U | (usage))
#define DIGITIZER(usage) (0x000D0000U | (usage))
#define USAGE_DIGITIZER  DIGITIZER(0x01)
#define USAGE_PEN        DIGITIZER(0x02)
#define USAGE_STYLUS     DIGITIZER(0x20)
#define USAGE_PRESSURE   DIGITIZER(0x30)
#define USAGE_IN_RANGE   DIGITIZER(0x32)
#define USAGE_INVERT     DIGITIZER(0x3C)
#define USAGE_TILT_X     DIGITIZER(0x3D)
#define USAGE_TILT_Y     DIGITIZER(0x3E)
#define USAGE_TIP        DIGITIZER(0x42)
#define USAGE_SECOND_TIP DIGITIZER(0x43)
#define USAGE_BARREL     DIGITIZER(0x44)
#define USAGE_ERASER     DIGITIZER(0x45)
#define USAGE_BARREL2    DIGITIZER(0x5A)

typedef struct
{
    uint32_t page;
    int32_t  minimum, maximum, physical_minimum, physical_maximum;
    int8_t   exponent;
    uint32_t unit, size, count, id;
} globals;

/** The layout of report @p id, made when it is the first field of a pen there. */
static usb_hid_pen_layout *layout(usb_hid_pen *out, uint8_t id)
{
    for(unsigned i = 0; i < out->count; i++)
        if(out->reports[i].report_id == id) return &out->reports[i];

    if(out->count == USB_HID_PEN_REPORTS) return NULL;

    usb_hid_pen_layout *l = &out->reports[out->count++];

    base_memset(l, 0, sizeof(*l));
    l->report_id = id;
    return l;
}

/** The field of @p l that @p usage is, or NULL. */
static usb_hid_field *slot(usb_hid_pen_layout *l, uint32_t usage)
{
    switch(usage)
    {
        case DESKTOP(0x30):
            return &l->x;
        case DESKTOP(0x31):
            return &l->y;
        case USAGE_PRESSURE:
            return &l->pressure;
        case USAGE_TILT_X:
            return &l->tilt_x;
        case USAGE_TILT_Y:
            return &l->tilt_y;
        case USAGE_IN_RANGE:
            return &l->in_range;
        case USAGE_TIP:
            return &l->tip;
        case USAGE_BARREL:
            return &l->barrel;
        case USAGE_BARREL2:
            return &l->barrel2;
        case USAGE_SECOND_TIP:  // Some tablets' second barrel button, when they have no Secondary Barrel Switch.
            return l->barrel2.present ? NULL : &l->barrel2;
        case USAGE_ERASER:
            return &l->eraser;
        case USAGE_INVERT:
            return &l->invert;
        default:
            return NULL;
    }
}

bool usb_hid_parse_pen(const uint8_t *d, size_t length, usb_hid_pen *out)
{
    globals  g     = {0}, stack[4];
    unsigned depth = 0, collections          = 0;
    uint32_t usages[LOCAL_USAGES], usage_min = 0, usage_max = 0, usage_count = 0;
    bool     has_range    = false;
    uint32_t offsets[256] = {0};  // Bits of each report ID so far.
    uint32_t collection_usage[COLLECTION_DEPTH];
    unsigned pens = 0;  // Collections that make a pen, open: a Pen, or a Digitizer's Stylus.

    base_memset(out, 0, sizeof(*out));

    for(size_t at = 0; at < length;)
    {
        uint8_t prefix = d[at];

        if(prefix == 0xFE)  // A long item.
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
        bool    clear  = false;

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
            case GLOBAL_PHYS_MIN:
                g.physical_minimum = svalue;
                break;
            case GLOBAL_PHYS_MAX:
                g.physical_maximum = bytes && g.physical_minimum >= 0 ? (int32_t)value : svalue;
                break;
            case GLOBAL_EXPONENT:
                g.exponent = (int8_t)(value & 8 ? (int32_t)(value & 0xF) - 16 : (int32_t)(value & 0xF));
                break;
            case GLOBAL_UNIT:
                g.unit = value;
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
                if(usage_count < LOCAL_USAGES) usages[usage_count++] = bytes == 4 ? value : (g.page << 16 | value);
                break;
            case LOCAL_USAGE_MIN:
                usage_min = bytes == 4 ? value : (g.page << 16 | value);
                has_range = true;
                break;
            case LOCAL_USAGE_MAX:
                usage_max = bytes == 4 ? value : (g.page << 16 | value);
                has_range = true;
                break;
            case MAIN_COLLECTION:
            {
                uint32_t usage = usage_count ? usages[0] : has_range ? usage_min : 0;
                bool     pen   = usage == USAGE_PEN;

                // A Digitizer's Stylus is a pen too, but not a touch screen's or a touch pad's finger.
                for(unsigned i = 0; i < collections && i < COLLECTION_DEPTH && usage == USAGE_STYLUS; i++)
                    if(collection_usage[i] == USAGE_DIGITIZER) pen = true;

                if(collections < COLLECTION_DEPTH) collection_usage[collections] = pen ? USAGE_PEN : usage;
                if(pen) pens++;

                collections++;
                clear = true;
                break;
            }
            case MAIN_END:
                if(collections)
                {
                    collections--;

                    if(collections < COLLECTION_DEPTH && collection_usage[collections] == USAGE_PEN && pens) pens--;
                }

                clear = true;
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
                        usage = usages[i];
                    else if(has_range && usage_min + (i - usage_count) <= usage_max)
                        usage = usage_min + (i - usage_count);
                    else if(usage_count)
                        usage = usages[usage_count - 1];

                    usb_hid_pen_layout *l = pens && usage && !relative ? layout(out, (uint8_t)g.id) : NULL;
                    usb_hid_field      *f = l ? slot(l, usage) : NULL;

                    if(f && !f->present)
                    {
                        *f = (usb_hid_field){.present   = true,
                                             .report_id = (uint8_t)g.id,
                                             .offset    = (uint16_t)*offset,
                                             .size      = (uint8_t)g.size,
                                             .relative  = relative,
                                             .minimum   = g.minimum,
                                             .maximum   = g.maximum};

                        if(f == &l->tilt_x)
                        {
                            l->tilt_physical_minimum = g.physical_minimum;
                            l->tilt_physical_maximum = g.physical_maximum;
                            l->tilt_exponent         = g.exponent;
                            l->tilt_degrees          = (g.unit & 0xFF) == UNIT_DEGREES;
                        }
                    }

                    *offset += g.size;
                }

                clear = true;
                break;
            }
            case MAIN_OUTPUT:
            case MAIN_FEATURE:
                clear = true;
                break;
            default:
                break;
        }

        if(clear)
        {
            usage_count = 0;
            has_range   = false;
        }

        at += 1 + bytes;
    }

    // Only the reports with a position are pens'.
    unsigned kept = 0;

    for(unsigned i = 0; i < out->count; i++)
        if(out->reports[i].x.present && out->reports[i].y.present) out->reports[kept++] = out->reports[i];

    out->count = (uint8_t)kept;
    return kept > 0;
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

    if(f->minimum < 0 && f->size && f->size < 32 && (value >> (f->size - 1) & 1)) value |= ~0U << f->size;

    return (int32_t)value;
}

/** A field's value from its minimum, kept inside its range. */
static uint32_t from_minimum(const usb_hid_field *f, const uint8_t *data, size_t length)
{
    int32_t value = field_value(f, data, length);

    if(value < f->minimum) value = f->minimum;
    if(f->maximum > f->minimum && value > f->maximum) value = f->maximum;

    return (uint32_t)(value - f->minimum);
}

static bool bit(const usb_hid_field *f, const uint8_t *data, size_t length)
{ return f->present && field_value(f, data, length) != 0; }

static int32_t clamp_degrees(int64_t value) { return value < -90 ? -90 : value > 90 ? 90 : (int32_t)value; }

/** A tilt in degrees: through the physical range when it is in degrees, otherwise the logical value as degrees. */
static int32_t tilt(const usb_hid_pen_layout *l, const usb_hid_field *f, const uint8_t *data, size_t length)
{
    int64_t value = field_value(f, data, length);

    if(!l->tilt_degrees || l->tilt_physical_maximum <= l->tilt_physical_minimum || f->maximum <= f->minimum)
        return clamp_degrees(value);

    value = l->tilt_physical_minimum +
            (value - f->minimum) * (l->tilt_physical_maximum - l->tilt_physical_minimum) / (f->maximum - f->minimum);

    for(int8_t e = l->tilt_exponent; e > 0; e--) value *= 10;
    for(int8_t e = l->tilt_exponent; e < 0; e++) value /= 10;

    return clamp_degrees(value);
}

bool usb_hid_decode_pen(const usb_hid_pen *pen, const uint8_t *report, size_t length, usb_pen_sample *out)
{
    const usb_hid_pen_layout *l = NULL;

    base_memset(out, 0, sizeof(*out));

    if(pen->report_ids)
    {
        if(!length) return false;

        for(unsigned i = 0; i < pen->count && !l; i++)
            if(pen->reports[i].report_id == report[0]) l = &pen->reports[i];

        report++;
        length--;
    }
    else if(pen->count)
        l = &pen->reports[0];

    if(!l) return false;

    out->x       = from_minimum(&l->x, report, length);
    out->y       = from_minimum(&l->y, report, length);
    out->x_range = (uint32_t)(l->x.maximum - l->x.minimum);
    out->y_range = (uint32_t)(l->y.maximum - l->y.minimum);

    if(l->pressure.present && l->pressure.maximum > l->pressure.minimum)
    {
        out->pressure       = from_minimum(&l->pressure, report, length);
        out->pressure_range = (uint32_t)(l->pressure.maximum - l->pressure.minimum);
    }

    if(l->tilt_x.present && l->tilt_y.present)
    {
        out->has_tilt = true;
        out->tilt_x   = tilt(l, &l->tilt_x, report, length);
        out->tilt_y   = tilt(l, &l->tilt_y, report, length);
    }

    // A pen without In Range is followed whenever it reports.
    out->in_range = l->in_range.present ? bit(&l->in_range, report, length) : true;
    out->eraser   = bit(&l->invert, report, length) || bit(&l->eraser, report, length);
    out->tip      = bit(&l->tip, report, length) || bit(&l->eraser, report, length);
    out->barrel   = bit(&l->barrel, report, length);
    out->barrel2  = bit(&l->barrel2, report, length);

    // A tablet whose In Range falls with the tip still down has let go of it.
    if(!out->in_range) out->tip = false;

    return true;
}

// ----- Wacom's PenPartner

#define PENPARTNER_PROXIMITY 0x80
#define PENPARTNER_BARREL    0x40
#define PENPARTNER_ERASER    0x20
#define PENPARTNER_TIP_FROM  24  ///< The pressure from which the tip touches: a pen resting on it, not one near.

bool usb_wacom_decode_penpartner(const uint8_t *p, size_t length, bool *proximity_seen, usb_pen_sample *out)
{
    base_memset(out, 0, sizeof(*out));

    if(length < USB_WACOM_PENPARTNER_SIZE || p[0] != USB_WACOM_PENPARTNER_ID) return false;

    if(p[5] & PENPARTNER_PROXIMITY) *proximity_seen = true;

    uint32_t x = (uint32_t)(p[1] | p[2] << 8), y = (uint32_t)(p[3] | p[4] << 8);

    // The pressure is a signed byte, -127 for none.
    int32_t pressure = (int8_t)p[6] + 127;

    out->x              = x < USB_WACOM_PENPARTNER_X_MAX ? x : USB_WACOM_PENPARTNER_X_MAX;
    out->y              = y < USB_WACOM_PENPARTNER_Y_MAX ? y : USB_WACOM_PENPARTNER_Y_MAX;
    out->x_range        = USB_WACOM_PENPARTNER_X_MAX;
    out->y_range        = USB_WACOM_PENPARTNER_Y_MAX;
    out->pressure_range = USB_WACOM_PENPARTNER_P_MAX;
    out->pressure       = pressure < 0 ? 0 : (uint32_t)pressure;
    out->in_range       = (p[5] & PENPARTNER_PROXIMITY) || !*proximity_seen;
    out->eraser         = p[5] & PENPARTNER_ERASER;
    out->barrel         = p[5] & PENPARTNER_BARREL;
    out->tip            = out->in_range && pressure >= PENPARTNER_TIP_FROM;

    if(!out->in_range) out->pressure = 0;

    return true;
}