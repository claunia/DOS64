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
 * @file hidp.c
 * @brief The HID profile's protocol over BR/EDR (D358, D373): HIDP's messages built and taken apart.
 *
 * Written from the Human Interface Device Profile 1.1.1, section 3.1.
 */

#include "hidp.h"

#define HEADER(type, parameter) ((uint8_t)((type) << 4 | ((parameter) & 0xF)))

bool hidp_parse(const uint8_t *message, size_t length, bool report_ids, hidp_message *out)
{
    *out = (hidp_message){0};

    if(length < 1) return false;

    out->type      = message[0] >> 4;
    out->parameter = message[0] & 0xF;

    switch(out->type)
    {
        case HIDP_HANDSHAKE:
        case HIDP_HID_CONTROL:
        case HIDP_GET_PROTOCOL:
        case HIDP_SET_PROTOCOL:
        case HIDP_GET_IDLE:
            return true;
        case HIDP_GET_REPORT:
        {
            size_t need = 1 + (report_ids ? 1 : 0) + (out->parameter & HIDP_GET_REPORT_SIZE ? 2 : 0);

            if(length < need) return false;

            out->report_type = out->parameter & 3;
            size_t at        = 1;

            if(report_ids) out->report_id = message[at++];

            if(out->parameter & HIDP_GET_REPORT_SIZE) out->buffer_size = (uint16_t)(message[at] | message[at + 1] << 8);

            return true;
        }
        case HIDP_SET_IDLE:
            if(length < 2) return false;
            out->data   = message + 1;
            out->length = 1;
            return true;
        case HIDP_SET_REPORT:
        case HIDP_DATA:
        case HIDP_DATC:
            out->report_type = out->parameter & 3;
            out->data        = message + 1;
            out->length      = length - 1;
            return true;
        default:
            return false;
    }
}

size_t hidp_handshake(uint8_t *out, uint8_t result)
{
    out[0] = HEADER(HIDP_HANDSHAKE, result);
    return 1;
}

size_t hidp_control(uint8_t *out, uint8_t operation)
{
    out[0] = HEADER(HIDP_HID_CONTROL, operation);
    return 1;
}

size_t hidp_get_report(uint8_t *out, uint8_t report_type, uint8_t report_id, uint16_t buffer_size)
{
    size_t n = 1;

    out[0] = HEADER(HIDP_GET_REPORT, (report_type & 3) | (buffer_size ? HIDP_GET_REPORT_SIZE : 0));

    if(report_id) out[n++] = report_id;

    if(buffer_size)
    {
        out[n++] = (uint8_t)buffer_size;
        out[n++] = (uint8_t)(buffer_size >> 8);
    }

    return n;
}

size_t hidp_report(uint8_t *out, size_t room, uint8_t type, uint8_t report_type, const uint8_t *report, size_t length)
{
    if(length + 1 > room) return 0;

    out[0] = HEADER(type, report_type & 3);

    for(size_t i = 0; i < length; i++) out[1 + i] = report[i];

    return length + 1;
}

size_t hidp_get_protocol(uint8_t *out)
{
    out[0] = HEADER(HIDP_GET_PROTOCOL, 0);
    return 1;
}

size_t hidp_set_protocol(uint8_t *out, uint8_t protocol)
{
    out[0] = HEADER(HIDP_SET_PROTOCOL, protocol & 1);
    return 1;
}

bool hidp_input_report(const hidp_message *m, const uint8_t **report, size_t *length)
{
    if(m->type != HIDP_DATA || m->report_type != HIDP_REPORT_INPUT || !m->length) return false;

    *report = m->data;
    *length = m->length;
    return true;
}

uint8_t hidp_boot_report(const hidp_message *m, const uint8_t **report, size_t *length)
{
    const uint8_t *data;
    size_t         n;

    if(!hidp_input_report(m, &data, &n)) return 0;

    if(data[0] == HIDP_BOOT_KEYBOARD_ID && n >= 9)
    {
        *report = data + 1;
        *length = 8;
        return HIDP_BOOT_KEYBOARD_ID;
    }

    if(data[0] == HIDP_BOOT_MOUSE_ID && n >= 4)
    {
        *report = data + 1;
        *length = n - 1 > 4 ? 4 : n - 1;
        return HIDP_BOOT_MOUSE_ID;
    }

    return 0;
}