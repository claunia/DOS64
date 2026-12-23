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
 * @file gatt.c
 * @brief The Generic Attribute Profile's client (D358, D373): its procedures as state machines over ATT's PDUs.
 *
 * Written from the Bluetooth Core Specification 5.4, volume 3, part G, section 4. Every handle a server gives is
 * checked to move a discovery forward inside its range, so that a server answering wrongly ends the procedure rather
 * than looping it.
 */

#include "gatt.h"

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static void copy(void *to, const void *from, size_t length)
{
    uint8_t       *t = to;
    const uint8_t *f = from;

    for(size_t i = 0; i < length; i++) t[i] = f[i];
}

static void emit(gatt_client *c, gatt_event *e)
{
    e->procedure = c->procedure;

    if(c->callback) c->callback(c->context, e);
}

static size_t done(gatt_client *c, uint8_t error)
{
    gatt_event e = {.type = GATT_DONE, .procedure = c->procedure, .error = error};

    c->procedure = GATT_IDLE;
    c->request   = 0;

    if(c->callback) c->callback(c->context, &e);

    return 0;
}

void gatt_init(gatt_client *c, uint16_t client_mtu, gatt_callback callback, void *context)
{
    *c            = (gatt_client){0};
    c->mtu        = ATT_MTU_DEFAULT;
    c->client_mtu = client_mtu < ATT_MTU_DEFAULT ? ATT_MTU_DEFAULT
                    : client_mtu > ATT_MTU_MAX   ? ATT_MTU_MAX
                                                 : client_mtu;
    c->callback   = callback;
    c->context    = context;
}

bool gatt_busy(const gatt_client *c) { return c->procedure != GATT_IDLE; }

static size_t begin(gatt_client *c, uint8_t procedure, uint8_t request, size_t length)
{
    c->procedure = procedure;
    c->request   = request;
    return length;
}

size_t gatt_exchange_mtu(gatt_client *c, uint8_t *out)
{
    if(gatt_busy(c)) return 0;

    return begin(c, GATT_EXCHANGE_MTU, ATT_EXCHANGE_MTU_REQ,
                 att_exchange_mtu(out, ATT_EXCHANGE_MTU_REQ, c->client_mtu));
}

static size_t services_request(gatt_client *c, uint8_t *out)
{
    att_uuid primary = att_uuid16(GATT_UUID_PRIMARY_SERVICE);

    if(c->procedure == GATT_DISCOVER_SERVICE_BY_UUID)
    {
        uint16_t short_uuid;
        uint8_t  value[16];
        size_t   length = 16;

        if(att_uuid_short(&c->uuid, &short_uuid))
        {
            value[0] = (uint8_t)short_uuid;
            value[1] = (uint8_t)(short_uuid >> 8);
            length   = 2;
        }
        else
            copy(value, c->uuid.bytes, 16);

        c->request = ATT_FIND_BY_TYPE_VALUE_REQ;
        return att_find_by_type_value_req(out, c->mtu, c->next, 0xFFFF, GATT_UUID_PRIMARY_SERVICE, value, length);
    }

    c->request = ATT_READ_BY_GROUP_TYPE_REQ;
    return att_read_by_type_req(out, ATT_READ_BY_GROUP_TYPE_REQ, c->next, 0xFFFF, &primary);
}

size_t gatt_discover_services(gatt_client *c, uint8_t *out)
{
    if(gatt_busy(c)) return 0;

    c->procedure = GATT_DISCOVER_SERVICES;
    c->next      = 1;
    c->end       = 0xFFFF;
    return services_request(c, out);
}

size_t gatt_discover_service_by_uuid(gatt_client *c, const att_uuid *uuid, uint8_t *out)
{
    if(gatt_busy(c)) return 0;

    c->procedure = GATT_DISCOVER_SERVICE_BY_UUID;
    c->uuid      = *uuid;
    c->next      = 1;
    c->end       = 0xFFFF;
    return services_request(c, out);
}

static size_t characteristics_request(gatt_client *c, uint8_t *out)
{
    att_uuid characteristic = att_uuid16(GATT_UUID_CHARACTERISTIC);

    return att_read_by_type_req(out, ATT_READ_BY_TYPE_REQ, c->next, c->end, &characteristic);
}

size_t gatt_discover_characteristics(gatt_client *c, uint16_t start, uint16_t end, uint8_t *out)
{
    if(gatt_busy(c)) return 0;

    c->procedure = GATT_DISCOVER_CHARACTERISTICS;
    c->next      = start ? start : 1;
    c->end       = end;

    if(c->next > end) return done(c, 0);

    return begin(c, GATT_DISCOVER_CHARACTERISTICS, ATT_READ_BY_TYPE_REQ, characteristics_request(c, out));
}

size_t gatt_discover_descriptors(gatt_client *c, uint16_t start, uint16_t end, uint8_t *out)
{
    if(gatt_busy(c)) return 0;

    c->procedure = GATT_DISCOVER_DESCRIPTORS;
    c->next      = start ? start : 1;
    c->end       = end;

    if(c->next > end) return done(c, 0);

    return begin(c, GATT_DISCOVER_DESCRIPTORS, ATT_FIND_INFORMATION_REQ, att_find_information_req(out, c->next, end));
}

size_t gatt_read(gatt_client *c, uint16_t handle, uint8_t *buffer, size_t room, uint8_t *out)
{
    if(gatt_busy(c)) return 0;

    c->handle = handle;
    c->buffer = buffer;
    c->room   = room;
    c->have   = 0;
    return begin(c, GATT_READ, ATT_READ_REQ, att_read_req(out, handle));
}

size_t gatt_write(gatt_client *c, uint16_t handle, const uint8_t *value, size_t length, uint8_t *out)
{
    if(gatt_busy(c)) return 0;

    size_t n = att_write(out, c->mtu, ATT_WRITE_REQ, handle, value, length);

    if(!n) return 0;

    c->handle = handle;
    return begin(c, GATT_WRITE, ATT_WRITE_REQ, n);
}

static size_t prepare_request(gatt_client *c, uint8_t *out)
{
    size_t part = c->room - c->have;

    if(part > (size_t)c->mtu - 5) part = (size_t)c->mtu - 5;

    c->sent    = part;
    c->request = ATT_PREPARE_WRITE_REQ;
    return att_prepare_write(out, c->mtu, ATT_PREPARE_WRITE_REQ, c->handle, (uint16_t)c->have, c->source + c->have,
                             part);
}

size_t gatt_write_long(gatt_client *c, uint16_t handle, const uint8_t *value, size_t length, uint8_t *out)
{
    if(gatt_busy(c) || length == 0 || length > ATT_VALUE_MAX) return 0;

    c->procedure = GATT_WRITE_LONG;
    c->handle    = handle;
    c->source    = value;
    c->room      = length;
    c->have      = 0;
    c->error     = 0;
    return prepare_request(c, out);
}

size_t gatt_configure(gatt_client *c, uint16_t ccc_handle, uint16_t bits, uint8_t *out)
{
    uint8_t value[2] = {(uint8_t)bits, (uint8_t)(bits >> 8)};

    return gatt_write(c, ccc_handle, value, 2, out);
}

size_t gatt_write_command(const gatt_client *c, uint16_t handle, const uint8_t *value, size_t length, uint8_t *out)
{ return att_write(out, c->mtu, ATT_WRITE_CMD, handle, value, length); }

void gatt_abort(gatt_client *c)
{
    if(gatt_busy(c)) done(c, GATT_ERROR_TIMEOUT);
}

/// Answers a request of the server's own client as a server with no attributes does.
static size_t serve(gatt_client *c, const att_pdu *p, uint8_t *out)
{
    switch(p->opcode)
    {
        case ATT_EXCHANGE_MTU_REQ:
        {
            uint16_t mtu = p->mtu < c->client_mtu ? p->mtu : c->client_mtu;

            if(mtu >= ATT_MTU_DEFAULT && c->procedure != GATT_EXCHANGE_MTU) c->mtu = mtu;

            return att_exchange_mtu(out, ATT_EXCHANGE_MTU_RSP, c->client_mtu);
        }
        case ATT_FIND_INFORMATION_REQ:
        case ATT_FIND_BY_TYPE_VALUE_REQ:
        case ATT_READ_BY_TYPE_REQ:
        case ATT_READ_BY_GROUP_TYPE_REQ:
            return att_error_rsp(out, p->opcode, p->start, ATT_ERROR_ATTRIBUTE_NOT_FOUND);
        case ATT_READ_MULTIPLE_REQ:
            return att_error_rsp(out, p->opcode, le16(p->value), ATT_ERROR_INVALID_HANDLE);
        case ATT_EXECUTE_WRITE_REQ:
            return att_opcode_only(out, ATT_EXECUTE_WRITE_RSP);
        default:
            return att_error_rsp(out, p->opcode, p->handle, ATT_ERROR_INVALID_HANDLE);
    }
}

static bool is_response(uint8_t opcode) { return opcode <= ATT_EXECUTE_WRITE_RSP && (opcode & 1); }

static size_t services(gatt_client *c, const att_pdu *p, uint8_t *out)
{
    size_t    cursor = 0;
    att_entry entry;
    uint16_t  last = 0;

    while(att_next(p, &cursor, &entry))
    {
        gatt_event e = {.type = GATT_SERVICE, .handle = entry.handle, .end = entry.end};

        if(entry.handle < c->next || entry.end < entry.handle) return done(c, GATT_ERROR_PROTOCOL);

        if(p->opcode == ATT_FIND_BY_TYPE_VALUE_RSP)
            e.uuid = c->uuid;
        else if(entry.value_length == 2)
            e.uuid = att_uuid16(le16(entry.value));
        else if(entry.value_length == 16)
            copy(e.uuid.bytes, entry.value, 16);
        else
            return done(c, GATT_ERROR_PROTOCOL);

        emit(c, &e);
        c->next = (uint16_t)(entry.end + 1);
        last    = entry.end;
    }

    if(last == 0xFFFF) return done(c, 0);

    return services_request(c, out);
}

static size_t characteristics(gatt_client *c, const att_pdu *p, uint8_t *out)
{
    size_t    cursor = 0;
    att_entry entry;

    if(p->entry != 7 && p->entry != 21) return done(c, GATT_ERROR_PROTOCOL);

    while(att_next(p, &cursor, &entry))
    {
        gatt_event e = {.type         = GATT_CHARACTERISTIC,
                        .handle       = entry.handle,
                        .properties   = entry.value[0],
                        .value_handle = le16(entry.value + 1)};

        if(entry.handle < c->next || entry.handle > c->end) return done(c, GATT_ERROR_PROTOCOL);

        if(entry.value_length == 5)
            e.uuid = att_uuid16(le16(entry.value + 3));
        else
            copy(e.uuid.bytes, entry.value + 3, 16);

        emit(c, &e);

        if(entry.handle == c->end) return done(c, 0);

        c->next = (uint16_t)(entry.handle + 1);
    }

    return characteristics_request(c, out);
}

static size_t descriptors(gatt_client *c, const att_pdu *p, uint8_t *out)
{
    size_t    cursor = 0;
    att_entry entry;

    while(att_next(p, &cursor, &entry))
    {
        gatt_event e = {.type = GATT_DESCRIPTOR, .handle = entry.handle, .uuid = entry.uuid};

        if(entry.handle < c->next || entry.handle > c->end) return done(c, GATT_ERROR_PROTOCOL);

        emit(c, &e);

        if(entry.handle == c->end) return done(c, 0);

        c->next = (uint16_t)(entry.handle + 1);
    }

    return att_find_information_req(out, c->next, c->end);
}

static size_t value_read(gatt_client *c)
{
    gatt_event e = {.type = GATT_VALUE, .handle = c->handle, .value = c->buffer, .length = c->have};

    emit(c, &e);
    return done(c, 0);
}

static size_t read_part(gatt_client *c, const att_pdu *p, uint8_t *out)
{
    if(p->value_length > c->room - c->have) return done(c, GATT_ERROR_TOO_LONG);

    copy(c->buffer + c->have, p->value, p->value_length);
    c->have += p->value_length;

    // A part that fills the MTU may have more after it.
    if(p->value_length == (size_t)c->mtu - 1 && c->have < ATT_VALUE_MAX)
        return begin(c, GATT_READ, ATT_READ_BLOB_REQ, att_read_blob_req(out, c->handle, (uint16_t)c->have));

    return value_read(c);
}

static size_t prepared(gatt_client *c, const att_pdu *p, uint8_t *out)
{
    bool same = p->handle == c->handle && p->offset == c->have && p->value_length == c->sent;

    for(size_t i = 0; same && i < c->sent; i++) same = p->value[i] == c->source[c->have + i];

    if(!same)
    {
        c->error   = GATT_ERROR_MISMATCH;
        c->request = ATT_EXECUTE_WRITE_REQ;
        return att_execute_write_req(out, ATT_EXECUTE_CANCEL);
    }

    c->have += c->sent;

    if(c->have < c->room) return prepare_request(c, out);

    c->request = ATT_EXECUTE_WRITE_REQ;
    return att_execute_write_req(out, ATT_EXECUTE_WRITE);
}

static size_t failed(gatt_client *c, const att_pdu *p, uint8_t *out)
{
    switch(c->procedure)
    {
        case GATT_DISCOVER_SERVICES:
        case GATT_DISCOVER_SERVICE_BY_UUID:
        case GATT_DISCOVER_CHARACTERISTICS:
        case GATT_DISCOVER_DESCRIPTORS:
            // Nothing more in the range ends a discovery as it should.
            return done(c, p->error == ATT_ERROR_ATTRIBUTE_NOT_FOUND ? 0 : p->error);
        case GATT_READ:
            // A Read Blob past a value exactly as long as the MTU's parts tells there is no more.
            if(c->request == ATT_READ_BLOB_REQ &&
               (p->error == ATT_ERROR_ATTRIBUTE_NOT_LONG || p->error == ATT_ERROR_INVALID_OFFSET))
                return value_read(c);
            return done(c, p->error);
        case GATT_WRITE_LONG:
            if(c->request == ATT_PREPARE_WRITE_REQ)
            {
                c->error   = p->error;
                c->request = ATT_EXECUTE_WRITE_REQ;
                return att_execute_write_req(out, ATT_EXECUTE_CANCEL);
            }
            return done(c, c->error ? c->error : p->error);
        default:
            return done(c, p->error);
    }
}

size_t gatt_receive(gatt_client *c, const uint8_t *pdu, size_t length, uint8_t *out)
{
    att_pdu p;

    if(!att_parse(pdu, length, &p))
    {
        if(length && is_response(pdu[0]) && gatt_busy(c)) return done(c, GATT_ERROR_PROTOCOL);

        return 0;
    }

    switch(p.opcode)
    {
        case ATT_HANDLE_VALUE_NTF:
        case ATT_HANDLE_VALUE_IND:
        {
            gatt_event e = {.type   = p.opcode == ATT_HANDLE_VALUE_NTF ? GATT_NOTIFICATION : GATT_INDICATION,
                            .handle = p.handle,
                            .value  = p.value,
                            .length = p.value_length};

            if(c->callback) c->callback(c->context, &e);

            return p.opcode == ATT_HANDLE_VALUE_IND ? att_opcode_only(out, ATT_HANDLE_VALUE_CFM) : 0;
        }
        case ATT_WRITE_CMD:
        case ATT_HANDLE_VALUE_CFM:
            return 0;
        default:
            break;
    }

    if(!is_response(p.opcode)) return serve(c, &p, out);
    if(!gatt_busy(c)) return 0;

    if(p.opcode == ATT_ERROR_RSP) return p.request == c->request ? failed(c, &p, out) : done(c, GATT_ERROR_PROTOCOL);

    if(p.opcode != c->request + 1) return done(c, GATT_ERROR_PROTOCOL);

    switch(p.opcode)
    {
        case ATT_EXCHANGE_MTU_RSP:
        {
            uint16_t mtu = p.mtu < c->client_mtu ? p.mtu : c->client_mtu;

            c->mtu = mtu < ATT_MTU_DEFAULT ? ATT_MTU_DEFAULT : mtu;
            return done(c, 0);
        }
        case ATT_READ_BY_GROUP_TYPE_RSP:
        case ATT_FIND_BY_TYPE_VALUE_RSP:
            return services(c, &p, out);
        case ATT_READ_BY_TYPE_RSP:
            return characteristics(c, &p, out);
        case ATT_FIND_INFORMATION_RSP:
            return descriptors(c, &p, out);
        case ATT_READ_RSP:
        case ATT_READ_BLOB_RSP:
            return read_part(c, &p, out);
        case ATT_WRITE_RSP:
            return done(c, 0);
        case ATT_PREPARE_WRITE_RSP:
            return prepared(c, &p, out);
        case ATT_EXECUTE_WRITE_RSP:
            return done(c, c->error);
        default:
            return done(c, GATT_ERROR_PROTOCOL);
    }
}