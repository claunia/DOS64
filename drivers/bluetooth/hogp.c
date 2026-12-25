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
 * @file hogp.c
 * @brief HID over GATT's report host (D358, D373): the HID service discovered and set up, its reports taken.
 *
 * Written from the HID over GATT Profile 1.0, the HID Service 1.0 and the Battery Service 1.0. Each step starts one
 * GATT procedure; its end, told through the GATT client's callback, moves to the next. What a device must have to be
 * used (its HID service, its Report Map, its reports' references) fails the setup when it cannot be read, with the ATT
 * error that tells the caller to pair or encrypt first; what is optional (HID Information, the Protocol Mode, the
 * battery) is passed over.
 */

#include "hogp.h"

enum
{
    S_IDLE,
    S_MTU,
    S_SERVICES,
    S_HID_CHARACTERISTICS,
    S_BATTERY_CHARACTERISTICS,
    S_DESCRIPTORS,
    S_REFERENCES,
    S_MAP,
    S_INFORMATION,
    S_PROTOCOL,
    S_SET_PROTOCOL,
    S_BATTERY,
    S_ENABLE,
    S_READY,
    S_FAILED,
};

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static hogp_report *report_of(hogp *h, uint16_t handle)
{
    for(uint8_t i = 0; i < h->report_count; i++)
        if(h->reports[i].handle == handle) return &h->reports[i];

    return NULL;
}

static void characteristic(hogp *h, const gatt_event *e)
{
    if(h->characteristic_count >= HOGP_CHARACTERISTICS_MAX)
    {
        h->step_error = HOGP_ERROR_TOO_MANY;
        return;
    }

    uint16_t uuid16 = 0;

    att_uuid_short(&e->uuid, &uuid16);

    uint8_t i                         = h->characteristic_count++;
    h->characteristics[i].declaration = e->handle;
    h->characteristics[i].value       = e->value_handle;
    h->characteristics[i].uuid16      = uuid16;
    h->characteristics[i].properties  = e->properties;
    h->characteristics[i].ccc         = 0;

    if(h->state == S_BATTERY_CHARACTERISTICS)
    {
        if(uuid16 == HOGP_UUID_BATTERY_LEVEL && !h->battery_level_handle)
        {
            h->battery_level_handle = e->value_handle;
            h->battery_properties   = e->properties;
        }

        return;
    }

    switch(uuid16)
    {
        case HOGP_UUID_REPORT_MAP:
            h->report_map = e->value_handle;
            break;
        case HOGP_UUID_HID_INFORMATION:
            h->hid_information = e->value_handle;
            break;
        case HOGP_UUID_PROTOCOL_MODE:
            h->protocol_mode_handle = e->value_handle;
            break;
        case HOGP_UUID_HID_CONTROL_POINT:
            h->control_point = e->value_handle;
            break;
        case HOGP_UUID_BOOT_KEYBOARD_INPUT:
            h->boot_keyboard_input = e->value_handle;
            break;
        case HOGP_UUID_BOOT_KEYBOARD_OUTPUT:
            h->boot_keyboard_output = e->value_handle;
            break;
        case HOGP_UUID_BOOT_MOUSE_INPUT:
            h->boot_mouse_input = e->value_handle;
            break;
        case HOGP_UUID_REPORT:
            if(h->report_count < HOGP_REPORTS_MAX)
            {
                hogp_report *r = &h->reports[h->report_count++];

                *r            = (hogp_report){0};
                r->handle     = e->value_handle;
                r->properties = e->properties;
            }
            break;
        default:
            break;
    }
}

static void descriptor(hogp *h, const gatt_event *e)
{
    uint16_t uuid16 = 0;

    if(!att_uuid_short(&e->uuid, &uuid16)) return;

    uint16_t     value = h->characteristics[h->index].value;
    hogp_report *r     = report_of(h, value);

    switch(uuid16)
    {
        case GATT_UUID_CCC:
            h->characteristics[h->index].ccc = e->handle;

            if(r) r->ccc = e->handle;
            if(value == h->boot_keyboard_input) h->boot_keyboard_input_ccc = e->handle;
            if(value == h->boot_mouse_input) h->boot_mouse_input_ccc = e->handle;
            if(value == h->battery_level_handle) h->battery_ccc = e->handle;
            break;
        case HOGP_UUID_REPORT_REFERENCE:
            if(r) r->reference = e->handle;
            break;
        case HOGP_UUID_EXTERNAL_REFERENCE:
            h->external_reference = true;
            break;
        default:
            break;
    }
}

static void notified(hogp *h, const gatt_event *e)
{
    if(!h->report) return;

    hogp_report *r = report_of(h, e->handle);

    if(r && r->type == HOGP_REPORT_INPUT)
        h->report(h->context, HOGP_INPUT, r->id, e->value, e->length);
    else if(e->handle && e->handle == h->boot_keyboard_input)
        h->report(h->context, HOGP_BOOT_KEYBOARD, 0, e->value, e->length);
    else if(e->handle && e->handle == h->boot_mouse_input)
        h->report(h->context, HOGP_BOOT_MOUSE, 0, e->value, e->length);
    else if(e->handle && e->handle == h->battery_level_handle && e->length >= 1)
    {
        h->has_battery   = true;
        h->battery_level = e->value[0];
        h->report(h->context, HOGP_BATTERY, 0, e->value, 1);
    }
}

static void event(void *context, const gatt_event *e)
{
    hogp *h = context;

    switch(e->type)
    {
        case GATT_SERVICE:
            if(att_uuid_is(&e->uuid, HOGP_UUID_HID_SERVICE) && !h->hid_start)
            {
                h->hid_start = e->handle;
                h->hid_end   = e->end;
            }
            else if(att_uuid_is(&e->uuid, HOGP_UUID_BATTERY_SERVICE) && !h->battery_start)
            {
                h->battery_start = e->handle;
                h->battery_end   = e->end;
            }
            break;
        case GATT_CHARACTERISTIC:
            characteristic(h, e);
            break;
        case GATT_DESCRIPTOR:
            descriptor(h, e);
            break;
        case GATT_VALUE:
            h->value_length = e->length;
            break;
        case GATT_NOTIFICATION:
        case GATT_INDICATION:
            notified(h, e);
            break;
        case GATT_DONE:
            h->waiting = false;

            if(!h->step_error) h->step_error = e->error;
            break;
        default:
            break;
    }
}

void hogp_init(hogp *h, uint8_t *map, size_t map_room, uint16_t mtu, hogp_report_callback report, void *context)
{
    *h          = (hogp){0};
    h->map      = map;
    h->map_room = map_room;
    h->report   = report;
    h->context  = context;
    gatt_init(&h->gatt, mtu, event, h);
}

static size_t fail(hogp *h, uint8_t error)
{
    h->state = S_FAILED;
    h->error = error;
    return 0;
}

static void next_state(hogp *h, uint8_t state)
{
    h->state = state;
    h->index = 0;
}

/** The set-up's end: ready, or, for a device with only a battery, HOGP_ERROR_NO_HID once its level is read. */
static void set_up(hogp *h)
{
    if(h->battery_only)
        fail(h, HOGP_ERROR_NO_HID);
    else
        next_state(h, S_READY);
}

/// The descriptors' range of characteristic @p i: from after its value to before the next one, or its service's end.
static bool descriptor_range(const hogp *h, uint8_t i, uint16_t *start, uint16_t *end)
{
    bool    hid   = i < h->hid_characteristics;
    uint8_t limit = hid ? h->hid_characteristics : h->characteristic_count;

    *start = (uint16_t)(h->characteristics[i].value + 1);
    *end   = i + 1 < limit ? (uint16_t)(h->characteristics[i + 1].declaration - 1) : hid ? h->hid_end : h->battery_end;
    return h->characteristics[i].value < 0xFFFF && *start <= *end;
}

static bool wants_descriptors(const hogp *h, uint8_t i)
{
    switch(h->characteristics[i].uuid16)
    {
        case HOGP_UUID_REPORT:
        case HOGP_UUID_REPORT_MAP:
        case HOGP_UUID_BOOT_KEYBOARD_INPUT:
        case HOGP_UUID_BOOT_MOUSE_INPUT:
            return i < h->hid_characteristics;
        case HOGP_UUID_BATTERY_LEVEL:
            return i >= h->hid_characteristics && (h->characteristics[i].properties & GATT_PROP_NOTIFY);
        default:
            return false;
    }
}

static size_t started(hogp *h, size_t n)
{
    if(n)
    {
        h->waiting    = true;
        h->step_error = 0;
    }

    return n;
}

/// Starts the next step that has something to do: its PDU's length, or 0 once ready or failed.
static size_t advance(hogp *h, uint8_t *out)
{
    for(;;)
    {
        switch(h->state)
        {
            case S_MTU:
                return started(h, gatt_exchange_mtu(&h->gatt, out));
            case S_SERVICES:
                return started(h, gatt_discover_services(&h->gatt, out));
            case S_HID_CHARACTERISTICS:
                return started(h, gatt_discover_characteristics(&h->gatt, h->hid_start, h->hid_end, out));
            case S_BATTERY_CHARACTERISTICS:
                return started(h, gatt_discover_characteristics(&h->gatt, h->battery_start, h->battery_end, out));
            case S_DESCRIPTORS:
                for(; h->index < h->characteristic_count; h->index++)
                {
                    uint16_t start, end;

                    if(wants_descriptors(h, h->index) && descriptor_range(h, h->index, &start, &end))
                        return started(h, gatt_discover_descriptors(&h->gatt, start, end, out));
                }
                next_state(h, S_REFERENCES);
                break;
            case S_REFERENCES:
                for(; h->index < h->report_count; h->index++)
                    if(h->reports[h->index].reference)
                        return started(
                            h, gatt_read(&h->gatt, h->reports[h->index].reference, h->small, sizeof(h->small), out));
                next_state(h, S_MAP);
                break;
            case S_MAP:
                if(h->battery_only)
                {
                    next_state(h, S_BATTERY);
                    break;
                }

                if(!h->report_map) return fail(h, HOGP_ERROR_NO_MAP);
                return started(h, gatt_read(&h->gatt, h->report_map, h->map, h->map_room, out));
            case S_INFORMATION:
                if(h->hid_information)
                    return started(h, gatt_read(&h->gatt, h->hid_information, h->small, sizeof(h->small), out));
                next_state(h, S_PROTOCOL);
                break;
            case S_PROTOCOL:
                if(h->protocol_mode_handle)
                    return started(h, gatt_read(&h->gatt, h->protocol_mode_handle, h->small, sizeof(h->small), out));
                next_state(h, S_SET_PROTOCOL);
                break;
            case S_SET_PROTOCOL:
                next_state(h, S_BATTERY);

                // A device left in the boot protocol is put in the report protocol, with no answer to wait for.
                if(h->has_protocol_mode && h->protocol_mode == HOGP_PROTOCOL_BOOT)
                {
                    uint8_t mode     = HOGP_PROTOCOL_REPORT;
                    h->protocol_mode = HOGP_PROTOCOL_REPORT;
                    h->more          = true;
                    return gatt_write_command(&h->gatt, h->protocol_mode_handle, &mode, 1, out);
                }
                break;
            case S_BATTERY:
                if(h->battery_level_handle && (h->battery_properties & GATT_PROP_READ))
                    return started(h, gatt_read(&h->gatt, h->battery_level_handle, h->small, sizeof(h->small), out));
                next_state(h, S_ENABLE);
                break;
            case S_ENABLE:
                for(; h->index < h->report_count; h->index++)
                    if(h->reports[h->index].type == HOGP_REPORT_INPUT && h->reports[h->index].ccc)
                        return started(h, gatt_configure(&h->gatt, h->reports[h->index].ccc, GATT_CCC_NOTIFY, out));
                if(h->index == h->report_count && h->battery_ccc)
                    return started(h, gatt_configure(&h->gatt, h->battery_ccc, GATT_CCC_NOTIFY, out));
                set_up(h);
                break;
            default:
                return 0;
        }
    }
}

/// The step's procedure ended with step_error: what it found is kept, and the step moves on.
static void complete(hogp *h)
{
    uint8_t error = h->step_error;

    switch(h->state)
    {
        case S_MTU:
            next_state(h, S_SERVICES);
            break;
        case S_SERVICES:
            if(error)
                fail(h, error);
            else if(!h->hid_start && h->battery_start)
            {
                // No HID: the battery alone, as for headphones or a phone.
                h->battery_only = true;
                next_state(h, S_BATTERY_CHARACTERISTICS);
            }
            else if(!h->hid_start)
                fail(h, HOGP_ERROR_NO_HID);
            else
                next_state(h, S_HID_CHARACTERISTICS);
            break;
        case S_HID_CHARACTERISTICS:
            h->hid_characteristics = h->characteristic_count;

            if(error)
                fail(h, error);
            else
                next_state(h, h->battery_start ? S_BATTERY_CHARACTERISTICS : S_DESCRIPTORS);
            break;
        case S_BATTERY_CHARACTERISTICS:
            if(error == HOGP_ERROR_TOO_MANY)
                fail(h, error);
            else
                next_state(h, S_DESCRIPTORS);
            break;
        case S_DESCRIPTORS:
            if(error && h->index < h->hid_characteristics)
                fail(h, error);
            else
                h->index++;
            break;
        case S_REFERENCES:
            if(error)
                fail(h, error);
            else if(h->value_length < 2)
                fail(h, GATT_ERROR_PROTOCOL);
            else
            {
                h->reports[h->index].id   = h->small[0];
                h->reports[h->index].type = h->small[1];
                h->index++;
            }
            break;
        case S_MAP:
            if(error)
                fail(h, error);
            else
            {
                h->map_length = h->value_length;
                next_state(h, S_INFORMATION);
            }
            break;
        case S_INFORMATION:
            if(!error && h->value_length >= 4)
            {
                h->bcd_hid      = le16(h->small);
                h->country_code = h->small[2];
                h->hid_flags    = h->small[3];
            }
            next_state(h, S_PROTOCOL);
            break;
        case S_PROTOCOL:
            if(!error && h->value_length >= 1)
            {
                h->has_protocol_mode = true;
                h->protocol_mode     = h->small[0];
            }
            next_state(h, S_SET_PROTOCOL);
            break;
        case S_BATTERY:
            if(!error && h->value_length >= 1)
            {
                h->has_battery   = true;
                h->battery_level = h->small[0];

                if(h->report) h->report(h->context, HOGP_BATTERY, 0, h->small, 1);
            }
            next_state(h, S_ENABLE);
            break;
        case S_ENABLE:
            if(error && h->index < h->report_count)
                fail(h, error);
            else if(h->index < h->report_count)
                h->index++;
            else
                set_up(h);
            break;
        default:
            break;
    }
}

size_t hogp_start(hogp *h, uint8_t *out)
{
    if(h->state != S_IDLE) return 0;

    next_state(h, S_MTU);
    return advance(h, out);
}

size_t hogp_receive(hogp *h, const uint8_t *pdu, size_t length, uint8_t *out)
{
    bool   was_waiting = h->waiting;
    size_t n           = gatt_receive(&h->gatt, pdu, length, out);

    if(n || !was_waiting || h->waiting) return n;

    complete(h);
    return advance(h, out);
}

bool hogp_more(const hogp *h) { return h->more; }

size_t hogp_poll(hogp *h, uint8_t *out)
{
    if(!h->more) return 0;

    h->more = false;
    return advance(h, out);
}

void hogp_abort(hogp *h)
{
    if(!h->waiting) return;

    gatt_abort(&h->gatt);
    fail(h, GATT_ERROR_TIMEOUT);
}

bool hogp_ready(const hogp *h) { return h->state == S_READY; }

bool hogp_failed(const hogp *h) { return h->state == S_FAILED; }

uint8_t hogp_error(const hogp *h) { return h->error; }

size_t hogp_usb_report(uint8_t id, const uint8_t *data, size_t length, uint8_t *out, size_t room)
{
    size_t prefix = id ? 1 : 0;

    if(length + prefix > room) return 0;

    if(id) out[0] = id;

    for(size_t i = 0; i < length; i++) out[prefix + i] = data[i];

    return length + prefix;
}