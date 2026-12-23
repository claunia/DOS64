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
 * @file sdp.c
 * @brief Bluetooth's Service Discovery Protocol, its client's pure half (D358, D373): data elements, the
 * ServiceSearchAttributeRequest and its continued responses, and HID's and A2DP's records.
 *
 * Written from the Bluetooth Core Specification 5.4, volume 3, part B, the HID Profile 1.1.1 and A2DP 1.3. Every
 * length a server sends is checked against the bytes there are before it is followed.
 */

#include "sdp.h"

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

static uint32_t be32(const uint8_t *p)
{ return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static uint8_t *put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
    return p + 2;
}

static void copy(void *to, const void *from, size_t length)
{
    uint8_t       *t = to;
    const uint8_t *f = from;

    for(size_t i = 0; i < length; i++) t[i] = f[i];
}

/// The Bluetooth Base UUID, 00000000-0000-1000-8000-00805F9B34FB.
static const uint8_t base_uuid[16] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00,
                                      0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB};

bool sdp_element_parse(const uint8_t *p, size_t length, sdp_element *out)
{
    if(length < 1) return false;

    uint8_t type   = p[0] >> 3;
    uint8_t index  = p[0] & 7;
    size_t  header = 1;
    size_t  size;

    switch(type)
    {
        case SDP_NIL:
            if(index != 0) return false;
            size = 0;
            break;
        case SDP_UINT:
        case SDP_INT:
            if(index > 4) return false;
            size = (size_t)1 << index;
            break;
        case SDP_UUID:
            if(index != 1 && index != 2 && index != 4) return false;
            size = (size_t)1 << index;
            break;
        case SDP_BOOL:
            if(index != 0) return false;
            size = 1;
            break;
        case SDP_TEXT:
        case SDP_SEQUENCE:
        case SDP_ALTERNATIVE:
        case SDP_URL:
            if(index < 5) return false;
            header += (size_t)1 << (index - 5);
            if(length < header) return false;
            size = index == 5 ? p[1] : index == 6 ? be16(p + 1) : be32(p + 1);
            break;
        default:
            return false;
    }

    if(size > length - header) return false;

    out->type   = type;
    out->data   = p + header;
    out->length = (uint32_t)size;
    out->size   = header + size;
    return true;
}

static bool validate(const sdp_element *e, unsigned depth)
{
    if(e->type != SDP_SEQUENCE && e->type != SDP_ALTERNATIVE) return true;
    if(depth >= SDP_DEPTH_MAX) return false;

    size_t cursor = 0;

    while(cursor < e->length)
    {
        sdp_element inner;

        if(!sdp_element_parse(e->data + cursor, e->length - cursor, &inner) || !validate(&inner, depth + 1))
            return false;

        cursor += inner.size;
    }

    return true;
}

bool sdp_validate(const uint8_t *p, size_t length)
{
    sdp_element e;

    return sdp_element_parse(p, length, &e) && e.size == length && validate(&e, 0);
}

bool sdp_next(const sdp_element *sequence, size_t *cursor, sdp_element *out)
{
    if(sequence->type != SDP_SEQUENCE && sequence->type != SDP_ALTERNATIVE) return false;
    if(*cursor >= sequence->length) return false;
    if(!sdp_element_parse(sequence->data + *cursor, sequence->length - *cursor, out)) return false;

    *cursor += out->size;
    return true;
}

bool sdp_uint(const sdp_element *e, uint64_t *value)
{
    if(e->type != SDP_UINT && e->type != SDP_BOOL) return false;
    if(e->length > 8) return false;

    uint64_t v = 0;

    for(uint32_t i = 0; i < e->length; i++) v = v << 8 | e->data[i];

    *value = v;
    return true;
}

bool sdp_int(const sdp_element *e, int64_t *value)
{
    if(e->type != SDP_INT || e->length > 8) return false;

    uint64_t v = e->data[0] & 0x80 ? ~(uint64_t)0 : 0;

    for(uint32_t i = 0; i < e->length; i++) v = v << 8 | e->data[i];

    *value = (int64_t)v;
    return true;
}

bool sdp_uuid128(const sdp_element *e, uint8_t uuid[16])
{
    if(e->type != SDP_UUID) return false;

    copy(uuid, base_uuid, 16);

    if(e->length == 2)
        copy(uuid + 2, e->data, 2);
    else
        copy(uuid, e->data, e->length);

    return true;
}

bool sdp_uuid_is(const sdp_element *e, uint16_t uuid16)
{
    uint8_t uuid[16];

    if(!sdp_uuid128(e, uuid)) return false;
    if(uuid[0] || uuid[1] || be16(uuid + 2) != uuid16) return false;

    for(int i = 4; i < 16; i++)
        if(uuid[i] != base_uuid[i]) return false;

    return true;
}

bool sdp_attribute(const sdp_element *record, uint16_t id, sdp_element *value)
{
    size_t      cursor = 0;
    sdp_element key;

    if(record->type != SDP_SEQUENCE) return false;

    while(sdp_next(record, &cursor, &key))
    {
        sdp_element v;

        if(!sdp_next(record, &cursor, &v)) return false;

        if(key.type == SDP_UINT && key.length == 2 && be16(key.data) == id)
        {
            *value = v;
            return true;
        }
    }

    return false;
}

bool sdp_record_has_class(const sdp_element *record, uint16_t uuid16)
{
    sdp_element list, uuid;
    size_t      cursor = 0;

    if(!sdp_attribute(record, SDP_ATTR_SERVICE_CLASS_ID_LIST, &list)) return false;

    while(sdp_next(&list, &cursor, &uuid))
        if(sdp_uuid_is(&uuid, uuid16)) return true;

    return false;
}

static bool uint16_of(const sdp_element *e, uint16_t *value)
{
    uint64_t v;

    if(!sdp_uint(e, &v) || v > 0xFFFF) return false;

    *value = (uint16_t)v;
    return true;
}

bool sdp_protocol_psm(const sdp_element *list, uint16_t protocol16, uint16_t *psm, uint16_t *version)
{
    sdp_element protocol;
    size_t      cursor = 0;
    bool        l2cap = false, found = false;
    uint16_t    p = 0, v = 0;

    // An alternative holds lists to choose from: the first that works is taken.
    if(list->type == SDP_ALTERNATIVE)
    {
        sdp_element inner;

        while(sdp_next(list, &cursor, &inner))
            if(sdp_protocol_psm(&inner, protocol16, psm, version)) return true;

        return false;
    }

    if(list->type != SDP_SEQUENCE) return false;

    while(sdp_next(list, &cursor, &protocol))
    {
        sdp_element uuid, parameter;
        size_t      inner = 0;

        if(protocol.type != SDP_SEQUENCE || !sdp_next(&protocol, &inner, &uuid)) continue;

        bool has_parameter = sdp_next(&protocol, &inner, &parameter);

        if(sdp_uuid_is(&uuid, SDP_UUID_L2CAP))
        {
            if(!has_parameter || !uint16_of(&parameter, &p)) return false;

            l2cap = true;
        }
        else if(sdp_uuid_is(&uuid, protocol16))
        {
            found = true;

            if(has_parameter && !uint16_of(&parameter, &v)) v = 0;
        }
    }

    if(!l2cap || !found) return false;

    *psm = p;

    if(version) *version = v;

    return true;
}

uint16_t sdp_profile_version(const sdp_element *record, uint16_t profile16)
{
    sdp_element list, profile;
    size_t      cursor = 0;

    if(!sdp_attribute(record, SDP_ATTR_PROFILE_DESCRIPTOR_LIST, &list)) return 0;

    while(sdp_next(&list, &cursor, &profile))
    {
        sdp_element uuid, version;
        size_t      inner = 0;
        uint16_t    v;

        if(profile.type != SDP_SEQUENCE || !sdp_next(&profile, &inner, &uuid)) continue;

        if(sdp_uuid_is(&uuid, profile16) && sdp_next(&profile, &inner, &version) && uint16_of(&version, &v)) return v;
    }

    return 0;
}

size_t sdp_search_attribute_request(uint8_t *out, size_t room, uint16_t transaction, const uint16_t *uuids,
                                    size_t uuid_count, const uint32_t *ranges, size_t range_count, uint16_t max_bytes,
                                    const uint8_t *continuation, size_t continuation_length)
{
    if(uuid_count < 1 || uuid_count > SDP_PATTERN_MAX || range_count < 1 || range_count > SDP_RANGES_MAX ||
       continuation_length > SDP_CONTINUATION_MAX || max_bytes < 7)
        return 0;

    size_t attributes = 0;

    for(size_t i = 0; i < range_count; i++) attributes += (ranges[i] >> 16) == (ranges[i] & 0xFFFF) ? 3 : 5;

    size_t parameters = 2 + uuid_count * 3 + 2 + 2 + attributes + 1 + continuation_length;

    if(SDP_PDU_HEADER + parameters > room) return 0;

    uint8_t *p = out;

    *p++ = SDP_SERVICE_SEARCH_ATTRIBUTE_REQUEST;
    p    = put16(p, transaction);
    p    = put16(p, (uint16_t)parameters);

    // The ServiceSearchPattern: a sequence (8-bit length) of 16-bit UUIDs.
    *p++ = SDP_SEQUENCE << 3 | 5;
    *p++ = (uint8_t)(uuid_count * 3);

    for(size_t i = 0; i < uuid_count; i++)
    {
        *p++ = SDP_UUID << 3 | 1;
        p    = put16(p, uuids[i]);
    }

    p = put16(p, max_bytes);

    // The AttributeIDList: 16-bit IDs and 32-bit ranges.
    *p++ = SDP_SEQUENCE << 3 | 5;
    *p++ = (uint8_t)attributes;

    for(size_t i = 0; i < range_count; i++)
    {
        uint16_t first = (uint16_t)(ranges[i] >> 16), last = (uint16_t)ranges[i];

        if(first == last)
        {
            *p++ = SDP_UINT << 3 | 1;
            p    = put16(p, first);
        }
        else
        {
            *p++ = SDP_UINT << 3 | 2;
            p    = put16(p, first);
            p    = put16(p, last);
        }
    }

    *p++ = (uint8_t)continuation_length;

    if(continuation_length) copy(p, continuation, continuation_length);

    p += continuation_length;
    return (size_t)(p - out);
}

bool sdp_query_init(sdp_query *q, uint8_t *buffer, size_t room, const uint16_t *uuids, size_t uuid_count,
                    const uint32_t *ranges, size_t range_count, uint16_t max_bytes)
{
    if(uuid_count < 1 || uuid_count > SDP_PATTERN_MAX || range_count < 1 || range_count > SDP_RANGES_MAX ||
       max_bytes < 7)
        return false;

    q->transaction         = 0;
    q->uuid_count          = (uint8_t)uuid_count;
    q->range_count         = (uint8_t)range_count;
    q->max_bytes           = max_bytes;
    q->continuation_length = 0;
    q->error               = 0;
    q->buffer              = buffer;
    q->room                = room;
    q->have                = 0;

    for(size_t i = 0; i < uuid_count; i++) q->uuids[i] = uuids[i];

    for(size_t i = 0; i < range_count; i++) q->ranges[i] = ranges[i];

    return true;
}

size_t sdp_query_request(sdp_query *q, uint8_t *out, size_t room)
{
    q->transaction++;

    return sdp_search_attribute_request(out, room, q->transaction, q->uuids, q->uuid_count, q->ranges, q->range_count,
                                        q->max_bytes, q->continuation, q->continuation_length);
}

int sdp_query_response(sdp_query *q, const uint8_t *pdu, size_t length)
{
    if(length < SDP_PDU_HEADER) return SDP_QUERY_MALFORMED;
    if(be16(pdu + 1) != q->transaction) return SDP_QUERY_MALFORMED;

    size_t parameters = be16(pdu + 3);

    if(parameters != length - SDP_PDU_HEADER) return SDP_QUERY_MALFORMED;

    const uint8_t *p = pdu + SDP_PDU_HEADER;

    if(pdu[0] == SDP_ERROR_RESPONSE)
    {
        if(parameters < 2) return SDP_QUERY_MALFORMED;

        q->error = be16(p);
        return SDP_QUERY_ERROR;
    }

    if(pdu[0] != SDP_SERVICE_SEARCH_ATTRIBUTE_RESPONSE || parameters < 3) return SDP_QUERY_MALFORMED;

    size_t count = be16(p);

    if(count > parameters - 3) return SDP_QUERY_MALFORMED;

    size_t continuation = p[2 + count];

    if(continuation > SDP_CONTINUATION_MAX || 2 + count + 1 + continuation != parameters) return SDP_QUERY_MALFORMED;
    if(count > q->room - q->have) return SDP_QUERY_TOO_LONG;

    copy(q->buffer + q->have, p + 2, count);
    q->have += count;
    copy(q->continuation, p + 2 + count + 1, continuation);
    q->continuation_length = (uint8_t)continuation;
    return continuation ? SDP_QUERY_MORE : SDP_QUERY_DONE;
}

bool sdp_query_result(const sdp_query *q, sdp_element *lists)
{
    if(!sdp_validate(q->buffer, q->have)) return false;

    sdp_element_parse(q->buffer, q->have, lists);
    return lists->type == SDP_SEQUENCE;
}

static bool flag(const sdp_element *record, uint16_t id)
{
    sdp_element e;
    uint64_t    v;

    return sdp_attribute(record, id, &e) && sdp_uint(&e, &v) && v != 0;
}

static uint16_t number(const sdp_element *record, uint16_t id)
{
    sdp_element e;
    uint16_t    v;

    return sdp_attribute(record, id, &e) && uint16_of(&e, &v) ? v : 0;
}

static bool report_descriptor(const sdp_element *record, const uint8_t **descriptor, size_t *length)
{
    sdp_element list, entry;
    size_t      cursor = 0;

    if(!sdp_attribute(record, SDP_ATTR_HID_DESCRIPTOR_LIST, &list)) return false;

    // A sequence of (type, descriptor) sequences; the descriptor is a text string of any bytes.
    while(sdp_next(&list, &cursor, &entry))
    {
        sdp_element type, data;
        size_t      inner = 0;
        uint64_t    t;

        if(entry.type != SDP_SEQUENCE || !sdp_next(&entry, &inner, &type) || !sdp_next(&entry, &inner, &data)) continue;

        if(sdp_uint(&type, &t) && t == SDP_HID_REPORT_DESCRIPTOR && data.type == SDP_TEXT && data.length)
        {
            *descriptor = data.data;
            *length     = data.length;
            return true;
        }
    }

    return false;
}

bool sdp_hid_record(const sdp_element *lists, sdp_hid_info *out)
{
    sdp_element record;
    size_t      cursor = 0;

    while(sdp_next(lists, &cursor, &record))
    {
        const uint8_t *descriptor;
        size_t         length;
        sdp_element    e;

        if(!sdp_record_has_class(&record, SDP_UUID_HID) || !report_descriptor(&record, &descriptor, &length)) continue;

        *out                   = (sdp_hid_info){0};
        out->descriptor        = descriptor;
        out->descriptor_length = length;
        out->control_psm       = SDP_HID_CONTROL_PSM;
        out->interrupt_psm     = SDP_HID_INTERRUPT_PSM;

        if(sdp_attribute(&record, SDP_ATTR_PROTOCOL_DESCRIPTOR_LIST, &e))
            sdp_protocol_psm(&e, SDP_UUID_HIDP, &out->control_psm, NULL);

        // The additional lists: a sequence of protocol descriptor lists, the interrupt channel's among them.
        if(sdp_attribute(&record, SDP_ATTR_ADDITIONAL_PROTOCOL_DESCRIPTOR, &e))
        {
            sdp_element list;
            size_t      inner = 0;

            while(sdp_next(&e, &inner, &list))
                if(sdp_protocol_psm(&list, SDP_UUID_HIDP, &out->interrupt_psm, NULL)) break;
        }

        out->profile_version      = sdp_profile_version(&record, SDP_UUID_HID);
        out->parser_version       = number(&record, SDP_ATTR_HID_PARSER_VERSION);
        out->subclass             = (uint8_t)number(&record, SDP_ATTR_HID_DEVICE_SUBCLASS);
        out->country_code         = (uint8_t)number(&record, SDP_ATTR_HID_COUNTRY_CODE);
        out->virtual_cable        = flag(&record, SDP_ATTR_HID_VIRTUAL_CABLE);
        out->reconnect_initiate   = flag(&record, SDP_ATTR_HID_RECONNECT_INITIATE);
        out->battery_power        = flag(&record, SDP_ATTR_HID_BATTERY_POWER);
        out->remote_wake          = flag(&record, SDP_ATTR_HID_REMOTE_WAKE);
        out->supervision_timeout  = number(&record, SDP_ATTR_HID_SUPERVISION_TIMEOUT);
        out->normally_connectable = flag(&record, SDP_ATTR_HID_NORMALLY_CONNECTABLE);
        out->boot_device          = flag(&record, SDP_ATTR_HID_BOOT_DEVICE);
        return true;
    }

    return false;
}

bool sdp_a2dp_sink_record(const sdp_element *lists, sdp_a2dp_info *out)
{
    sdp_element record;
    size_t      cursor = 0;

    while(sdp_next(lists, &cursor, &record))
    {
        sdp_element list;

        if(!sdp_record_has_class(&record, SDP_UUID_AUDIO_SINK)) continue;
        if(!sdp_attribute(&record, SDP_ATTR_PROTOCOL_DESCRIPTOR_LIST, &list)) continue;

        *out = (sdp_a2dp_info){0};

        if(!sdp_protocol_psm(&list, SDP_UUID_AVDTP, &out->psm, &out->avdtp_version)) continue;

        out->a2dp_version = sdp_profile_version(&record, SDP_UUID_ADVANCED_AUDIO);
        out->features     = number(&record, SDP_ATTR_A2DP_SUPPORTED_FEATURES);
        return true;
    }

    return false;
}

bool sdp_rfcomm_channel(const sdp_element *list, uint8_t *channel)
{
    sdp_element protocol;
    size_t      cursor = 0;

    if(list->type == SDP_ALTERNATIVE)
    {
        sdp_element inner;

        while(sdp_next(list, &cursor, &inner))
            if(sdp_rfcomm_channel(&inner, channel)) return true;

        return false;
    }

    if(list->type != SDP_SEQUENCE) return false;

    while(sdp_next(list, &cursor, &protocol))
    {
        sdp_element uuid, parameter;
        size_t      inner = 0;
        uint64_t    v;

        if(protocol.type != SDP_SEQUENCE || !sdp_next(&protocol, &inner, &uuid)) continue;

        if(sdp_uuid_is(&uuid, SDP_UUID_RFCOMM) && sdp_next(&protocol, &inner, &parameter) && sdp_uint(&parameter, &v) &&
           v >= 1 && v <= 30)
        {
            *channel = (uint8_t)v;
            return true;
        }
    }

    return false;
}

bool sdp_rfcomm_record(const sdp_element *lists, const uint16_t *classes, int count, uint16_t profile16,
                       sdp_rfcomm_info *out)
{
    // The classes in the order asked: a headset's HSP 1.2 class before the older one, say.
    for(int c = 0; c < count; c++)
    {
        sdp_element record;
        size_t      cursor = 0;

        while(sdp_next(lists, &cursor, &record))
        {
            sdp_element list;

            if(!sdp_record_has_class(&record, classes[c])) continue;
            if(!sdp_attribute(&record, SDP_ATTR_PROTOCOL_DESCRIPTOR_LIST, &list)) continue;

            *out = (sdp_rfcomm_info){.service_class = classes[c]};

            if(!sdp_rfcomm_channel(&list, &out->channel)) continue;

            out->version       = sdp_profile_version(&record, profile16);
            out->features      = number(&record, SDP_ATTR_SUPPORTED_FEATURES);
            out->remote_volume = flag(&record, SDP_ATTR_REMOTE_AUDIO_VOLUME);
            return true;
        }
    }

    return false;
}

static uint8_t *put_uuid16(uint8_t *p, uint16_t uuid)
{
    *p++ = 0x19;
    return put16(p, uuid);
}

static uint8_t *put_attribute(uint8_t *p, uint16_t id)
{
    *p++ = 0x09;
    return put16(p, id);
}

size_t sdp_rfcomm_service(uint8_t *out, size_t room, const uint16_t *classes, int count, uint8_t channel,
                          uint16_t profile16, uint16_t version, const char *name, int32_t features)
{
    size_t name_length = 0;

    while(name && name[name_length]) name_length++;

    if(count < 1 || count > 8 || name_length > 64) return 0;

    // The attributes' bytes, then the sequence's header of two bytes (35h and their length) before them.
    size_t body = 8 + (5 + 3 * (size_t)count) + 17 + 8 + 13 + (name ? 5 + name_length : 0) + (features >= 0 ? 6 : 0);

    if(body + 2 > room || body > 255) return 0;

    uint8_t *p = out;

    *p++ = 0x35;
    *p++ = (uint8_t)body;

    p    = put_attribute(p, SDP_ATTR_SERVICE_RECORD_HANDLE);
    *p++ = 0x0A;

    for(int i = 0; i < 4; i++) *p++ = 0;

    p    = put_attribute(p, SDP_ATTR_SERVICE_CLASS_ID_LIST);
    *p++ = 0x35;
    *p++ = (uint8_t)(3 * count);

    for(int i = 0; i < count; i++) p = put_uuid16(p, classes[i]);

    p    = put_attribute(p, SDP_ATTR_PROTOCOL_DESCRIPTOR_LIST);
    *p++ = 0x35;
    *p++ = 12;
    *p++ = 0x35;
    *p++ = 3;
    p    = put_uuid16(p, SDP_UUID_L2CAP);
    *p++ = 0x35;
    *p++ = 5;
    p    = put_uuid16(p, SDP_UUID_RFCOMM);
    *p++ = 0x08;
    *p++ = channel;

    p    = put_attribute(p, SDP_ATTR_BROWSE_GROUP_LIST);
    *p++ = 0x35;
    *p++ = 3;
    p    = put_uuid16(p, SDP_UUID_PUBLIC_BROWSE_ROOT);

    p    = put_attribute(p, SDP_ATTR_PROFILE_DESCRIPTOR_LIST);
    *p++ = 0x35;
    *p++ = 8;
    *p++ = 0x35;
    *p++ = 6;
    p    = put_uuid16(p, profile16);
    *p++ = 0x09;
    p    = put16(p, version);

    if(name)
    {
        p    = put_attribute(p, SDP_ATTR_SERVICE_NAME);
        *p++ = 0x25;
        *p++ = (uint8_t)name_length;
        copy(p, name, name_length);
        p += name_length;
    }

    if(features >= 0)
    {
        p    = put_attribute(p, SDP_ATTR_SUPPORTED_FEATURES);
        *p++ = 0x09;
        p    = put16(p, (uint16_t)features);
    }

    return (size_t)(p - out);
}

// ----- The server

/** Whether @p uuid is somewhere in @p e, nested sequences included. */
static bool holds_uuid(const sdp_element *e, const uint8_t uuid[16], int depth)
{
    uint8_t value[16];

    if(sdp_uuid128(e, value))
    {
        for(int i = 0; i < 16; i++)
            if(value[i] != uuid[i]) return false;

        return true;
    }
    if(depth >= SDP_DEPTH_MAX) return false;

    size_t      cursor = 0;
    sdp_element item;

    while(sdp_next(e, &cursor, &item))
        if(holds_uuid(&item, uuid, depth + 1)) return true;

    return false;
}

/** Whether @p record holds every UUID of the ServiceSearchPattern @p pattern. */
static bool matches(const sdp_record *record, const sdp_element *pattern)
{
    sdp_element r, item;
    size_t      cursor = 0;
    uint8_t     uuid[16];

    if(!sdp_element_parse(record->data, record->length, &r)) return false;

    while(sdp_next(pattern, &cursor, &item))
        if(!sdp_uuid128(&item, uuid) || !holds_uuid(&r, uuid, 0)) return false;

    return true;
}

/** Whether attribute @p id is in the AttributeIDList @p ids: IDs (16 bits) and ranges (32 bits, first and last). */
static bool asked(const sdp_element *ids, uint16_t id)
{
    sdp_element item;
    size_t      cursor = 0;
    uint64_t    v;

    while(sdp_next(ids, &cursor, &item))
    {
        if(!sdp_uint(&item, &v)) continue;
        if(item.length == 2 && v == id) return true;
        if(item.length == 4 && id >= (v >> 16) && id <= (v & 0xFFFF)) return true;
    }

    return false;
}

/** A record's ServiceRecordHandle, or 0xFFFFFFFF. */
static uint32_t handle_of(const sdp_record *record)
{
    sdp_element r, value;
    uint64_t    v;

    if(!sdp_element_parse(record->data, record->length, &r) || !sdp_attribute(&r, 0x0000, &value) ||
       !sdp_uint(&value, &v))
        return 0xFFFFFFFF;

    return (uint32_t)v;
}

/** Writes a sequence's header for @p length bytes of contents (16-bit length): its 3 bytes. */
static uint8_t *sequence_header(uint8_t *p, size_t length)
{
    p[0] = SDP_SEQUENCE << 3 | 6;
    return put16(p + 1, (uint16_t)length);
}

/** Appends @p record's attributes that @p ids asks for, as one attribute list, at @p p with @p room: its bytes, or 0.
 */
static size_t attribute_list(const sdp_record *record, const sdp_element *ids, uint8_t *p, size_t room)
{
    sdp_element r, key, value;
    size_t      cursor = 0, n = 3;
    uint64_t    id;

    if(room < 3 || !sdp_element_parse(record->data, record->length, &r)) return 0;

    while(sdp_next(&r, &cursor, &key) && sdp_next(&r, &cursor, &value))
    {
        if(!sdp_uint(&key, &id) || !asked(ids, (uint16_t)id)) continue;
        if(n + key.size + value.size > room) return 0;

        copy(p + n, key.data - (key.size - key.length), key.size);
        copy(p + n + key.size, value.data - (value.size - value.length), value.size);
        n += key.size + value.size;
    }

    sequence_header(p, n - 3);
    return n;
}

static size_t error_answer(uint8_t *out, uint16_t transaction, uint16_t code)
{
    out[0] = SDP_ERROR_RESPONSE;
    put16(out + 1, transaction);
    put16(out + 3, 2);
    put16(out + 5, code);
    return 7;
}

size_t sdp_server_answer(const sdp_record *records, int count, const uint8_t *request, size_t length, uint8_t *out,
                         size_t room)
{
    if(length < SDP_PDU_HEADER || room < SDP_PDU_HEADER + 4) return 0;

    uint8_t        pdu         = request[0];
    uint16_t       transaction = be16(request + 1);
    size_t         n           = be16(request + 3);
    const uint8_t *p           = request + SDP_PDU_HEADER, *end;

    if(n != length - SDP_PDU_HEADER) return error_answer(out, transaction, SDP_ERROR_INVALID_SIZE);

    end = p + n;

    sdp_element pattern = {0}, ids = {0};
    uint32_t    handle = 0;
    uint16_t    most;

    // Each request's parameters, in their order, then its continuation state.
    if(pdu == SDP_SERVICE_SEARCH_REQUEST || pdu == SDP_SERVICE_SEARCH_ATTRIBUTE_REQUEST)
    {
        if(!sdp_element_parse(p, (size_t)(end - p), &pattern) || pattern.type != SDP_SEQUENCE ||
           !sdp_validate(p, pattern.size))
            return error_answer(out, transaction, SDP_ERROR_INVALID_SYNTAX);

        p += pattern.size;
    }
    else if(pdu == SDP_SERVICE_ATTRIBUTE_REQUEST)
    {
        if(end - p < 4) return error_answer(out, transaction, SDP_ERROR_INVALID_SYNTAX);

        handle = be32(p);
        p += 4;
    }
    else
        return error_answer(out, transaction, SDP_ERROR_INVALID_SYNTAX);

    if(end - p < 2) return error_answer(out, transaction, SDP_ERROR_INVALID_SYNTAX);

    most = be16(p);
    p += 2;

    if(pdu != SDP_SERVICE_SEARCH_REQUEST)
    {
        if(!sdp_element_parse(p, (size_t)(end - p), &ids) || ids.type != SDP_SEQUENCE || !sdp_validate(p, ids.size))
            return error_answer(out, transaction, SDP_ERROR_INVALID_SYNTAX);

        p += ids.size;
    }

    if(end - p < 1 || end - p != 1 + p[0] || (p[0] != 0 && p[0] != 2))
        return error_answer(out, transaction, SDP_ERROR_INVALID_STATE);

    size_t offset = p[0] == 2 ? be16(p + 1) : 0;

    // The whole answer's parameters (bar the continuation state), put together, then the part asked for.
    uint8_t whole[SDP_SERVER_ANSWER_MAX];
    size_t  total = 0;

    if(pdu == SDP_SERVICE_SEARCH_REQUEST)
    {
        uint16_t found = 0;

        for(int i = 0; i < count && found < most && 4 + 4 * (found + 1u) <= sizeof(whole); i++)
            if(matches(&records[i], &pattern))
            {
                uint32_t h = handle_of(&records[i]);

                whole[4 + 4 * found]     = (uint8_t)(h >> 24);
                whole[4 + 4 * found + 1] = (uint8_t)(h >> 16);
                whole[4 + 4 * found + 2] = (uint8_t)(h >> 8);
                whole[4 + 4 * found + 3] = (uint8_t)h;
                found++;
            }

        put16(whole, found);
        put16(whole + 2, found);

        // Few enough handles for one answer: no continuation.
        size_t answer = 4 + 4u * found;

        if(offset || SDP_PDU_HEADER + answer + 1 > room) return error_answer(out, transaction, SDP_ERROR_INVALID_STATE);

        out[0] = SDP_SERVICE_SEARCH_RESPONSE;
        put16(out + 1, transaction);
        put16(out + 3, (uint16_t)(answer + 1));
        copy(out + SDP_PDU_HEADER, whole, answer);
        out[SDP_PDU_HEADER + answer] = 0;
        return SDP_PDU_HEADER + answer + 1;
    }

    if(pdu == SDP_SERVICE_ATTRIBUTE_REQUEST)
    {
        int i = 0;

        while(i < count && handle_of(&records[i]) != handle) i++;

        if(i == count) return error_answer(out, transaction, SDP_ERROR_INVALID_HANDLE);

        total = attribute_list(&records[i], &ids, whole, sizeof(whole));
    }
    else
    {
        total = 3;

        for(int i = 0; i < count; i++)
            if(matches(&records[i], &pattern))
            {
                size_t one = attribute_list(&records[i], &ids, whole + total, sizeof(whole) - total);

                if(!one) break;

                total += one;
            }

        sequence_header(whole, total - 3);
    }

    if(!total || offset > total) return error_answer(out, transaction, SDP_ERROR_INVALID_STATE);

    // As many bytes as the client takes and the PDU holds, and where the next part starts.
    size_t part = total - offset, fits = room - SDP_PDU_HEADER - 2 - 3;

    if(most && part > most) part = most;
    if(part > fits) part = fits;

    bool more = offset + part < total;

    out[0] =
        pdu == SDP_SERVICE_ATTRIBUTE_REQUEST ? SDP_SERVICE_ATTRIBUTE_RESPONSE : SDP_SERVICE_SEARCH_ATTRIBUTE_RESPONSE;
    put16(out + 1, transaction);
    put16(out + 3, (uint16_t)(2 + part + (more ? 3 : 1)));
    put16(out + SDP_PDU_HEADER, (uint16_t)part);
    copy(out + SDP_PDU_HEADER + 2, whole + offset, part);

    uint8_t *c = out + SDP_PDU_HEADER + 2 + part;

    if(more)
    {
        c[0] = 2;
        put16(c + 1, (uint16_t)(offset + part));
        return (size_t)(c + 3 - out);
    }

    c[0] = 0;
    return (size_t)(c + 1 - out);
}