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
 * @file att.c
 * @brief Bluetooth's Attribute Protocol (D358, D373): PDUs built and taken apart.
 *
 * Written from the Bluetooth Core Specification 5.4, volume 3, part F, section 3.4.
 */

#include "att.h"

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint8_t *put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    return p + 2;
}

static void copy(void *to, const void *from, size_t length)
{
    uint8_t       *t = to;
    const uint8_t *f = from;

    for(size_t i = 0; i < length; i++) t[i] = f[i];
}

/// The Bluetooth Base UUID, 00000000-0000-1000-8000-00805F9B34FB, little-endian.
static const uint8_t base_uuid[16] = {0xFB, 0x34, 0x9B, 0x5F, 0x80, 0x00, 0x00, 0x80,
                                      0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

att_uuid att_uuid16(uint16_t uuid16)
{
    att_uuid u;

    copy(u.bytes, base_uuid, 16);
    put16(u.bytes + 12, uuid16);
    return u;
}

bool att_uuid_short(const att_uuid *uuid, uint16_t *uuid16)
{
    for(int i = 0; i < 16; i++)
        if(i != 12 && i != 13 && uuid->bytes[i] != base_uuid[i]) return false;

    *uuid16 = le16(uuid->bytes + 12);
    return true;
}

bool att_uuid_is(const att_uuid *uuid, uint16_t uuid16)
{
    uint16_t v;

    return att_uuid_short(uuid, &v) && v == uuid16;
}

bool att_uuid_equal(const att_uuid *a, const att_uuid *b)
{
    for(int i = 0; i < 16; i++)
        if(a->bytes[i] != b->bytes[i]) return false;

    return true;
}

static bool read_uuid(const uint8_t *p, size_t length, att_uuid *out)
{
    if(length == 2)
        *out = att_uuid16(le16(p));
    else if(length == 16)
        copy(out->bytes, p, 16);
    else
        return false;

    return true;
}

static void rest(att_pdu *out, const uint8_t *pdu, size_t length, size_t fixed)
{
    out->value        = pdu + fixed;
    out->value_length = length - fixed;
}

bool att_parse(const uint8_t *pdu, size_t length, att_pdu *out)
{
    *out = (att_pdu){0};

    if(length < 1) return false;

    out->opcode = pdu[0];

    switch(pdu[0])
    {
        case ATT_ERROR_RSP:
            if(length != 5) return false;
            out->request = pdu[1];
            out->handle  = le16(pdu + 2);
            out->error   = pdu[4];
            return true;
        case ATT_EXCHANGE_MTU_REQ:
        case ATT_EXCHANGE_MTU_RSP:
            if(length != 3) return false;
            out->mtu = le16(pdu + 1);
            return true;
        case ATT_FIND_INFORMATION_REQ:
            if(length != 5) return false;
            out->start = le16(pdu + 1);
            out->end   = le16(pdu + 3);
            return true;
        case ATT_FIND_INFORMATION_RSP:
        {
            if(length < 2) return false;
            size_t entry = pdu[1] == ATT_FORMAT_UUID16 ? 4 : pdu[1] == ATT_FORMAT_UUID128 ? 18 : 0;
            if(!entry || length - 2 < entry || (length - 2) % entry) return false;
            out->format = pdu[1];
            out->entry  = (uint8_t)entry;
            rest(out, pdu, length, 2);
            return true;
        }
        case ATT_FIND_BY_TYPE_VALUE_REQ:
            if(length < 7) return false;
            out->start  = le16(pdu + 1);
            out->end    = le16(pdu + 3);
            out->type16 = le16(pdu + 5);
            rest(out, pdu, length, 7);
            return true;
        case ATT_FIND_BY_TYPE_VALUE_RSP:
            if(length < 5 || (length - 1) % 4) return false;
            out->entry = 4;
            rest(out, pdu, length, 1);
            return true;
        case ATT_READ_BY_TYPE_REQ:
        case ATT_READ_BY_GROUP_TYPE_REQ:
            if(length < 5 || !read_uuid(pdu + 5, length - 5, &out->uuid)) return false;
            out->start = le16(pdu + 1);
            out->end   = le16(pdu + 3);
            return true;
        case ATT_READ_BY_TYPE_RSP:
        case ATT_READ_BY_GROUP_TYPE_RSP:
        {
            size_t least = pdu[0] == ATT_READ_BY_TYPE_RSP ? 2 : 4;
            if(length < 2 || pdu[1] < least || length - 2 < pdu[1] || (length - 2) % pdu[1]) return false;
            out->entry = pdu[1];
            rest(out, pdu, length, 2);
            return true;
        }
        case ATT_READ_REQ:
            if(length != 3) return false;
            out->handle = le16(pdu + 1);
            return true;
        case ATT_READ_BLOB_REQ:
            if(length != 5) return false;
            out->handle = le16(pdu + 1);
            out->offset = le16(pdu + 3);
            return true;
        case ATT_READ_MULTIPLE_REQ:
            if(length < 5 || (length - 1) % 2) return false;
            out->entry = 2;
            rest(out, pdu, length, 1);
            return true;
        case ATT_READ_RSP:
        case ATT_READ_BLOB_RSP:
        case ATT_READ_MULTIPLE_RSP:
            rest(out, pdu, length, 1);
            return true;
        case ATT_WRITE_REQ:
        case ATT_WRITE_CMD:
        case ATT_HANDLE_VALUE_NTF:
        case ATT_HANDLE_VALUE_IND:
            if(length < 3) return false;
            out->handle = le16(pdu + 1);
            rest(out, pdu, length, 3);
            return true;
        case ATT_PREPARE_WRITE_REQ:
        case ATT_PREPARE_WRITE_RSP:
            if(length < 5) return false;
            out->handle = le16(pdu + 1);
            out->offset = le16(pdu + 3);
            rest(out, pdu, length, 5);
            return true;
        case ATT_EXECUTE_WRITE_REQ:
            if(length != 2 || pdu[1] > ATT_EXECUTE_WRITE) return false;
            out->format = pdu[1];
            return true;
        case ATT_WRITE_RSP:
        case ATT_EXECUTE_WRITE_RSP:
        case ATT_HANDLE_VALUE_CFM:
            return length == 1;
        default:
            return false;
    }
}

bool att_next(const att_pdu *pdu, size_t *cursor, att_entry *out)
{
    if(!pdu->entry || *cursor + pdu->entry > pdu->value_length) return false;

    const uint8_t *p = pdu->value + *cursor;

    *out        = (att_entry){0};
    out->handle = le16(p);

    switch(pdu->opcode)
    {
        case ATT_FIND_INFORMATION_RSP:
            read_uuid(p + 2, pdu->entry - 2u, &out->uuid);
            break;
        case ATT_FIND_BY_TYPE_VALUE_RSP:
            out->end = le16(p + 2);
            break;
        case ATT_READ_BY_TYPE_RSP:
            out->value        = p + 2;
            out->value_length = pdu->entry - 2u;
            break;
        case ATT_READ_BY_GROUP_TYPE_RSP:
            out->end          = le16(p + 2);
            out->value        = p + 4;
            out->value_length = pdu->entry - 4u;
            break;
        case ATT_READ_MULTIPLE_REQ:
            break;
        default:
            return false;
    }

    *cursor += pdu->entry;
    return true;
}

size_t att_exchange_mtu(uint8_t *out, uint8_t opcode, uint16_t mtu)
{
    out[0] = opcode;
    put16(out + 1, mtu);
    return 3;
}

static size_t range(uint8_t *out, uint8_t opcode, uint16_t start, uint16_t end)
{
    out[0] = opcode;
    put16(out + 1, start);
    put16(out + 3, end);
    return 5;
}

size_t att_find_information_req(uint8_t *out, uint16_t start, uint16_t end)
{ return range(out, ATT_FIND_INFORMATION_REQ, start, end); }

size_t att_find_by_type_value_req(uint8_t *out, uint16_t mtu, uint16_t start, uint16_t end, uint16_t type16,
                                  const uint8_t *value, size_t length)
{
    if(7 + length > mtu) return 0;

    range(out, ATT_FIND_BY_TYPE_VALUE_REQ, start, end);
    put16(out + 5, type16);
    copy(out + 7, value, length);
    return 7 + length;
}

size_t att_read_by_type_req(uint8_t *out, uint8_t opcode, uint16_t start, uint16_t end, const att_uuid *uuid)
{
    uint16_t short_uuid;

    range(out, opcode, start, end);

    if(att_uuid_short(uuid, &short_uuid))
    {
        put16(out + 5, short_uuid);
        return 7;
    }

    copy(out + 5, uuid->bytes, 16);
    return 21;
}

size_t att_read_req(uint8_t *out, uint16_t handle)
{
    out[0] = ATT_READ_REQ;
    put16(out + 1, handle);
    return 3;
}

size_t att_read_blob_req(uint8_t *out, uint16_t handle, uint16_t offset)
{ return range(out, ATT_READ_BLOB_REQ, handle, offset); }

size_t att_read_multiple_req(uint8_t *out, uint16_t mtu, const uint16_t *handles, size_t count)
{
    if(count < 2 || 1 + count * 2 > mtu) return 0;

    out[0] = ATT_READ_MULTIPLE_REQ;

    for(size_t i = 0; i < count; i++) put16(out + 1 + i * 2, handles[i]);

    return 1 + count * 2;
}

size_t att_write(uint8_t *out, uint16_t mtu, uint8_t opcode, uint16_t handle, const uint8_t *value, size_t length)
{
    if(3 + length > mtu) return 0;

    out[0] = opcode;
    put16(out + 1, handle);
    copy(out + 3, value, length);
    return 3 + length;
}

size_t att_prepare_write(uint8_t *out, uint16_t mtu, uint8_t opcode, uint16_t handle, uint16_t offset,
                         const uint8_t *value, size_t length)
{
    if(5 + length > mtu) return 0;

    range(out, opcode, handle, offset);
    copy(out + 5, value, length);
    return 5 + length;
}

size_t att_execute_write_req(uint8_t *out, uint8_t flags)
{
    out[0] = ATT_EXECUTE_WRITE_REQ;
    out[1] = flags;
    return 2;
}

size_t att_opcode_only(uint8_t *out, uint8_t opcode)
{
    out[0] = opcode;
    return 1;
}

size_t att_error_rsp(uint8_t *out, uint8_t request, uint16_t handle, uint8_t error)
{
    out[0] = ATT_ERROR_RSP;
    out[1] = request;
    put16(out + 2, handle);
    out[4] = error;
    return 5;
}

size_t att_value(uint8_t *out, uint16_t mtu, uint8_t opcode, uint16_t handle, const uint8_t *value, size_t length)
{
    size_t fixed = opcode == ATT_HANDLE_VALUE_NTF || opcode == ATT_HANDLE_VALUE_IND ? 3 : 1;

    if(mtu < fixed) return 0;
    if(length > mtu - fixed) length = mtu - fixed;

    out[0] = opcode;

    if(fixed == 3) put16(out + 1, handle);

    copy(out + fixed, value, length);
    return fixed + length;
}

size_t att_list_start(uint8_t *out, uint8_t opcode, uint8_t format)
{
    out[0] = opcode;

    if(opcode == ATT_FIND_BY_TYPE_VALUE_RSP) return 1;

    out[1] = format;
    return 2;
}

size_t att_list_add(uint8_t *out, size_t used, uint16_t mtu, const att_entry *entry)
{
    uint8_t *p = out + used;
    size_t   size;

    switch(out[0])
    {
        case ATT_FIND_INFORMATION_RSP:
            size = out[1] == ATT_FORMAT_UUID16 ? 4 : 18;
            break;
        case ATT_FIND_BY_TYPE_VALUE_RSP:
            size = 4;
            break;
        case ATT_READ_BY_TYPE_RSP:
            size = out[1];
            if(entry->value_length != size - 2) return 0;
            break;
        case ATT_READ_BY_GROUP_TYPE_RSP:
            size = out[1];
            if(entry->value_length != size - 4) return 0;
            break;
        default:
            return 0;
    }

    if(used + size > mtu) return 0;

    put16(p, entry->handle);

    switch(out[0])
    {
        case ATT_FIND_INFORMATION_RSP:
            if(size == 4)
            {
                uint16_t short_uuid;

                if(!att_uuid_short(&entry->uuid, &short_uuid)) return 0;

                put16(p + 2, short_uuid);
            }
            else
                copy(p + 2, entry->uuid.bytes, 16);
            break;
        case ATT_FIND_BY_TYPE_VALUE_RSP:
            put16(p + 2, entry->end);
            break;
        case ATT_READ_BY_TYPE_RSP:
            copy(p + 2, entry->value, entry->value_length);
            break;
        default:
            put16(p + 2, entry->end);
            copy(p + 4, entry->value, entry->value_length);
            break;
    }

    return used + size;
}