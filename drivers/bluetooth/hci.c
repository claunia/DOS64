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
 * @file hci.c
 * @brief Bluetooth's Host Controller Interface, what touches no controller: commands built, packets put together,
 * events taken apart (D359).
 *
 * Written from the Bluetooth Core Specification 5.4 and its Supplement. An event that reports several devices (Inquiry
 * Result, LE Advertising Report) is taken as one record a device, each record's fields together, as FreeBSD's ng_hci
 * and every controller tried send them; controllers send one device an event anyway.
 */

#include "hci.h"

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t le24(const uint8_t *p) { return (uint32_t)(p[0] | p[1] << 8 | p[2] << 16); }

static void copy(void *to, const void *from, size_t length)
{
    uint8_t       *t = to;
    const uint8_t *f = from;

    for(size_t i = 0; i < length; i++) t[i] = f[i];
}

size_t hci_command(uint8_t *out, uint16_t opcode, const void *parameters, uint8_t length)
{
    out[0] = (uint8_t)opcode;
    out[1] = (uint8_t)(opcode >> 8);
    out[2] = length;

    if(length) copy(out + HCI_COMMAND_HEADER, parameters, length);

    return HCI_COMMAND_HEADER + (size_t)length;
}

uint64_t hci_event_mask(void)
{
    // Volume 4, part E, 7.3.1: bits 0 to 12 (inquiry, connections, names, encryption, remote features), 15 to 17
    // (hardware error, flush, role change), 19 to 34 (modes, link keys, PIN codes, inquiry results with RSSI, remote
    // extended features), 43 to 53 (synchronous connections, sniff subrating, extended inquiry results, encryption key
    // refresh, Secure Simple Pairing), 55 and 56 (link supervision timeout, enhanced flush), 58 to 61 (passkey and
    // keypress notifications, remote host features, LE Meta).
    static const uint8_t ranges[][2] = {
        { 0, 12},
        {15, 17},
        {19, 34},
        {43, 53},
        {55, 56},
        {58, 61}
    };
    uint64_t mask = 0;

    for(size_t i = 0; i < sizeof(ranges) / sizeof(ranges[0]); i++)
        for(unsigned bit = ranges[i][0]; bit <= ranges[i][1]; bit++) mask |= 1ULL << bit;

    return mask;
}

void hci_reassembly_init(hci_reassembly *r, uint8_t type)
{
    r->type    = type;
    r->have    = 0;
    r->need    = 0;
    r->skip    = 0;
    r->dropped = 0;
}

void hci_reassemble(hci_reassembly *r, const uint8_t *data, size_t length, hci_packet_function function, void *context)
{
    size_t header = r->type == HCI_EVENT_PACKET ? HCI_EVENT_HEADER
                    : r->type == HCI_SCO_PACKET ? HCI_SCO_HEADER
                                                : HCI_ACL_HEADER;

    while(length)
    {
        size_t take;

        if(r->skip)
        {
            take = r->skip < length ? r->skip : length;
            r->skip -= (uint16_t)take;
        }
        else if(!r->need)
        {
            take = header - r->have < length ? header - r->have : length;
            copy(r->buffer + r->have, data, take);
            r->have += (uint16_t)take;

            if(r->have == header)
            {
                size_t total = header + (r->type == HCI_EVENT_PACKET ? r->buffer[1]
                                         : r->type == HCI_SCO_PACKET ? r->buffer[2]
                                                                     : le16(r->buffer + 2));

                if(total > sizeof(r->buffer))
                {
                    r->skip = (uint16_t)(total - header);
                    r->have = 0;
                    r->dropped++;
                }
                else
                    r->need = (uint16_t)total;
            }
        }
        else
        {
            take = (size_t)(r->need - r->have) < length ? (size_t)(r->need - r->have) : length;
            copy(r->buffer + r->have, data, take);
            r->have += (uint16_t)take;
        }

        data += take;
        length -= take;

        if(r->need && r->have == r->need)
        {
            function(context, r->type, r->buffer, r->need);
            r->have = 0;
            r->need = 0;
        }
    }
}

bool hci_command_result(const uint8_t *event, size_t length, uint16_t *opcode, uint8_t *status,
                        const uint8_t **parameters, size_t *parameters_length)
{
    if(length < HCI_EVENT_HEADER || length < (size_t)HCI_EVENT_HEADER + event[1]) return false;

    length = (size_t)HCI_EVENT_HEADER + event[1];

    if(event[0] == HCI_EV_COMMAND_COMPLETE && length >= 5)
    {
        *opcode            = le16(event + 3);
        // Only a NOP's has no status.
        *status            = length > 5 ? event[5] : 0;
        *parameters        = length > 5 ? event + 6 : event + 5;
        *parameters_length = length > 5 ? length - 6 : 0;
        return true;
    }

    if(event[0] == HCI_EV_COMMAND_STATUS && length >= 6)
    {
        *status            = event[2];
        *opcode            = le16(event + 4);
        *parameters        = event + 6;
        *parameters_length = 0;
        return true;
    }

    return false;
}

size_t bt_copy_name(char out[BT_NAME_MAX + 1], const uint8_t *name, size_t length)
{
    size_t used = 0;

    for(size_t i = 0; i < length && name[i];)
    {
        uint8_t lead  = name[i];
        size_t  size  = lead < 0x80                    ? 1
                        : lead >= 0xC2 && lead <= 0xDF ? 2
                        : lead >= 0xE0 && lead <= 0xEF ? 3
                        : lead >= 0xF0 && lead <= 0xF4 ? 4
                                                       : 0;
        bool    valid = size && i + size <= length;

        for(size_t k = 1; valid && k < size; k++) valid = (name[i + k] & 0xC0) == 0x80;

        if(valid && size == 1 && (lead < 0x20 || lead == 0x7F)) valid = false;

        if(!valid) size = 1;

        if(used + size > BT_NAME_MAX) break;

        if(valid)
            copy(out + used, name + i, size);
        else
            out[used] = '?';

        used += size;
        i += size;
    }

    out[used] = '\0';
    return used;
}

void bt_parse_data(const uint8_t *data, size_t length, bt_heard *heard)
{
    for(size_t i = 0; i < length;)
    {
        uint8_t size = data[i];

        // A structure of length 0 ends the data: the rest is padding.
        if(!size || i + 1 + size > length) break;

        uint8_t        type  = data[i + 1];
        const uint8_t *value = data + i + 2;
        size_t         n     = (size_t)size - 1;

        switch(type)
        {
            case 0x08:  // Shortened Local Name.
                if(heard->flags & BT_HEARD_NAME_COMPLETE) break;
                bt_copy_name(heard->name, value, n);
                heard->flags |= BT_HEARD_NAME;
                break;
            case 0x09:  // Complete Local Name.
                bt_copy_name(heard->name, value, n);
                heard->flags |= BT_HEARD_NAME | BT_HEARD_NAME_COMPLETE;
                break;
            case 0x0D:  // Class of Device.
                if(n < 3) break;
                heard->device_class = le24(value);
                heard->flags |= BT_HEARD_CLASS;
                break;
            case 0x19:  // Appearance.
                if(n < 2) break;
                heard->appearance = le16(value);
                heard->flags |= BT_HEARD_APPEARANCE;
                break;
            default:
                break;
        }

        i += 1 + (size_t)size;
    }
}

int hci_inquiry_results(const uint8_t *event, size_t length, bt_heard *out, int max)
{
    if(length < 3 || length < (size_t)HCI_EVENT_HEADER + event[1]) return 0;

    length = (size_t)HCI_EVENT_HEADER + event[1];

    uint8_t code = event[0];
    size_t  record;

    switch(code)
    {
        case HCI_EV_INQUIRY_RESULT:
        case HCI_EV_INQUIRY_RESULT_RSSI:
            record = 14;
            break;
        case HCI_EV_EXTENDED_INQUIRY_RESULT:
            record = 254;
            break;
        default:
            return 0;
    }

    int count = 0;

    for(unsigned i = 0; i < event[2] && count < max && 3 + (i + 1) * record <= length; i++)
    {
        const uint8_t *p = event + 3 + i * record;
        bt_heard      *h = &out[count++];

        *h = (bt_heard){.address_type = BT_ADDRESS_BREDR, .flags = BT_HEARD_CLASS | BT_HEARD_PAGE};
        copy(h->address, p, 6);
        h->page_scan_repetition_mode = p[6];

        // Inquiry Result has two reserved bytes after the repetition mode, the others one.
        size_t at       = code == HCI_EV_INQUIRY_RESULT ? 9 : 8;
        h->device_class = le24(p + at);
        h->clock_offset = le16(p + at + 3);

        if(code != HCI_EV_INQUIRY_RESULT)
        {
            h->rssi = (int8_t)p[at + 5];
            h->flags |= BT_HEARD_RSSI;
        }

        if(code == HCI_EV_EXTENDED_INQUIRY_RESULT) bt_parse_data(p + 14, 240, h);
    }

    return count;
}

int hci_advertising_reports(const uint8_t *event, size_t length, bt_heard *out, int max)
{
    if(length < 4 || length < (size_t)HCI_EVENT_HEADER + event[1]) return 0;

    length = (size_t)HCI_EVENT_HEADER + event[1];

    if(event[0] != HCI_EV_LE_META || event[2] != HCI_LE_EV_ADVERTISING_REPORT) return 0;

    int    count = 0;
    size_t at    = 4;

    for(unsigned i = 0; i < event[3] && count < max; i++)
    {
        // Event type, address type, address, data's length, data, RSSI.
        if(at + 9 > length || at + 9 + event[at + 8] + 1 > length) break;

        const uint8_t *p    = event + at;
        uint8_t        size = p[8];
        bt_heard      *h    = &out[count++];

        // Address types 2 and 3 are identities the controller resolved, public and random.
        *h = (bt_heard){.address_type = (p[1] & 1) ? BT_ADDRESS_LE_RANDOM : BT_ADDRESS_LE_PUBLIC};
        copy(h->address, p + 2, 6);

        // ADV_IND and ADV_DIRECT_IND take connections; a scan response (4) does not tell.
        if(p[0] <= 1) h->flags |= BT_HEARD_CONNECTABLE;

        bt_parse_data(p + 9, size, h);

        int8_t rssi = (int8_t)p[9 + size];

        // 127: not available.
        if(rssi != 127)
        {
            h->rssi = rssi;
            h->flags |= BT_HEARD_RSSI;
        }

        at += 10 + (size_t)size;
    }

    return count;
}

bool hci_remote_name(const uint8_t *event, size_t length, uint8_t *status, uint8_t address[6],
                     char name[BT_NAME_MAX + 1])
{
    if(length < 9 || event[0] != HCI_EV_REMOTE_NAME_COMPLETE || length < (size_t)HCI_EVENT_HEADER + event[1] ||
       event[1] < 7)
        return false;

    length  = (size_t)HCI_EVENT_HEADER + event[1];
    *status = event[2];
    copy(address, event + 3, 6);
    bt_copy_name(name, event + 9, length - 9);
    return true;
}

// ----- Connections

static void put16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

size_t hci_create_connection(uint8_t *out, const uint8_t address[6], uint8_t page_scan_repetition_mode,
                             uint16_t clock_offset, bool role_switch)
{
    copy(out, address, 6);
    // DM1, DH1, DM3, DH3, DM5 and DH5: every ACL packet of the basic rate; the controller leaves out what it lacks.
    put16(out + 6, 0xCC18);
    out[8] = page_scan_repetition_mode;
    out[9] = 0;
    put16(out + 10, clock_offset);
    out[12] = role_switch ? 1 : 0;
    return 13;
}

size_t hci_disconnect(uint8_t *out, uint16_t handle, uint8_t reason)
{
    put16(out, handle);
    out[2] = reason;
    return 3;
}

hci_le_parameters hci_le_default_parameters(void)
{ return (hci_le_parameters){.interval_min = 0x0018, .interval_max = 0x0028, .latency = 0, .timeout = 0x002A}; }

bool hci_le_parameters_valid(const hci_le_parameters *p)
{
    if(p->interval_min < 6 || p->interval_max > 3200 || p->interval_min > p->interval_max) return false;
    if(p->latency > 499 || p->timeout < 10 || p->timeout > 3200) return false;

    // The timeout, in 10 ms, longer than (1 + latency) * interval_max * 1.25 ms * 2.
    return (uint32_t)p->timeout * 4 > (uint32_t)(1 + p->latency) * p->interval_max;
}

/** The connection's parameters, as LE Create Connection, its extended form and LE Connection Update take them. */
static void put_parameters(uint8_t *out, const hci_le_parameters *p)
{
    put16(out, p->interval_min);
    put16(out + 2, p->interval_max);
    put16(out + 4, p->latency);
    put16(out + 6, p->timeout);
    put16(out + 8, 0);  // The connection events' length, as the controller sees fit.
    put16(out + 10, 0);
}

size_t hci_le_create_connection(uint8_t *out, const uint8_t address[6], uint8_t address_type,
                                const hci_le_parameters *p)
{
    put16(out, 0x0060);      // Scanning 60 ms...
    put16(out + 2, 0x0030);  // ...30 ms of it.
    out[4] = 0;              // The address given, not the filter accept list.
    out[5] = address_type == BT_ADDRESS_LE_RANDOM ? 1 : 0;
    copy(out + 6, address, 6);
    out[12] = 0;  // DOS64's public address.
    put_parameters(out + 13, p);
    return 25;
}

size_t hci_le_extended_create_connection(uint8_t *out, const uint8_t address[6], uint8_t address_type,
                                         const hci_le_parameters *p)
{
    out[0] = 0;  // The address given.
    out[1] = 0;  // From DOS64's public address.
    out[2] = address_type == BT_ADDRESS_LE_RANDOM ? 1 : 0;
    copy(out + 3, address, 6);
    out[9] = 1;  // The 1M PHY only.
    put16(out + 10, 0x0060);
    put16(out + 12, 0x0030);
    put_parameters(out + 14, p);
    return 26;
}

size_t hci_le_connection_update(uint8_t *out, uint16_t handle, const hci_le_parameters *p)
{
    put16(out, handle);
    put_parameters(out + 2, p);
    return 14;
}

size_t hci_acl(uint8_t *out, uint16_t handle, uint8_t boundary, const uint8_t *data, size_t length)
{
    put16(out, (uint16_t)((handle & 0x0FFF) | (boundary & 3) << 12));
    put16(out + 2, (uint16_t)length);

    if(length) copy(out + HCI_ACL_HEADER, data, length);

    return HCI_ACL_HEADER + length;
}

bool hci_acl_parse(const uint8_t *packet, size_t length, uint16_t *handle, uint8_t *boundary, const uint8_t **data,
                   size_t *data_length)
{
    if(length < HCI_ACL_HEADER) return false;

    uint16_t size = le16(packet + 2);

    if(length < (size_t)HCI_ACL_HEADER + size) return false;

    *handle      = le16(packet) & 0x0FFF;
    *boundary    = (uint8_t)(packet[1] >> 4 & 3);
    *data        = packet + HCI_ACL_HEADER;
    *data_length = size;
    return true;
}

/** The event's length, its header and parameters, when @p length holds it all and it is at least @p least; or 0. */
static size_t event_length(const uint8_t *event, size_t length, size_t least)
{
    if(length < HCI_EVENT_HEADER || length < (size_t)HCI_EVENT_HEADER + event[1]) return 0;

    length = (size_t)HCI_EVENT_HEADER + event[1];
    return length >= least ? length : 0;
}

bool hci_connection_complete(const uint8_t *event, size_t length, hci_connection *out)
{
    if(event_length(event, length, 3) && event[0] == HCI_EV_CONNECTION_COMPLETE)
    {
        if(!event_length(event, length, 13)) return false;

        *out = (hci_connection){.status       = event[2],
                                .handle       = le16(event + 3) & 0x0FFF,
                                .address_type = BT_ADDRESS_BREDR,
                                .link_type    = event[11],
                                .role         = HCI_ROLE_CENTRAL,
                                .encrypted    = event[12] != 0};
        copy(out->address, event + 5, 6);
        return true;
    }

    if(!event_length(event, length, 3) || event[0] != HCI_EV_LE_META) return false;

    bool enhanced = event[2] == HCI_LE_EV_ENHANCED_CONNECTION_COMPLETE;

    if(event[2] != HCI_LE_EV_CONNECTION_COMPLETE && !enhanced) return false;

    // Subevent, status, handle, role, address type, address; the enhanced one's two private addresses; interval,
    // latency, timeout, clock accuracy.
    const uint8_t *p  = event + 3;
    size_t         at = enhanced ? 23 : 11;

    if(!event_length(event, length, 3 + at + 7)) return false;

    *out = (hci_connection){.status       = p[0],
                            .handle       = le16(p + 1) & 0x0FFF,
                            .role         = p[3],
                            .address_type = (p[4] & 1) ? BT_ADDRESS_LE_RANDOM : BT_ADDRESS_LE_PUBLIC,
                            .link_type    = HCI_LINK_ACL,
                            .le           = true};
    copy(out->address, p + 5, 6);
    out->parameters.interval_min = out->parameters.interval_max = le16(p + at);
    out->parameters.latency                                     = le16(p + at + 2);
    out->parameters.timeout                                     = le16(p + at + 4);
    return true;
}

bool hci_disconnection_complete(const uint8_t *event, size_t length, uint8_t *status, uint16_t *handle, uint8_t *reason)
{
    if(!event_length(event, length, 6) || event[0] != HCI_EV_DISCONNECTION_COMPLETE) return false;

    *status = event[2];
    *handle = le16(event + 3) & 0x0FFF;
    *reason = event[5];
    return true;
}

bool hci_connection_request(const uint8_t *event, size_t length, uint8_t address[6], uint32_t *device_class,
                            uint8_t *link_type)
{
    if(!event_length(event, length, 12) || event[0] != HCI_EV_CONNECTION_REQUEST) return false;

    copy(address, event + 2, 6);
    *device_class = le24(event + 8);
    *link_type    = event[11];
    return true;
}

bool hci_role_change(const uint8_t *event, size_t length, uint8_t *status, uint8_t address[6], uint8_t *role)
{
    if(!event_length(event, length, 10) || event[0] != HCI_EV_ROLE_CHANGE) return false;

    *status = event[2];
    copy(address, event + 3, 6);
    *role = event[9];
    return true;
}

int hci_completed_packets(const uint8_t *event, size_t length, uint16_t *handles, uint16_t *counts, int max)
{
    length = event_length(event, length, 3);

    if(!length || event[0] != HCI_EV_COMPLETED_PACKETS) return 0;

    int n = 0;

    for(unsigned i = 0; i < event[2] && n < max && 3 + (i + 1) * 4 <= length; i++)
    {
        handles[n] = le16(event + 3 + i * 4) & 0x0FFF;
        counts[n]  = le16(event + 5 + i * 4);
        n++;
    }

    return n;
}

bool hci_le_connection_update_complete(const uint8_t *event, size_t length, uint8_t *status, uint16_t *handle,
                                       hci_le_parameters *p)
{
    if(!event_length(event, length, 12) || event[0] != HCI_EV_LE_META || event[2] != HCI_LE_EV_CONNECTION_UPDATE)
        return false;

    *status         = event[3];
    *handle         = le16(event + 4) & 0x0FFF;
    p->interval_min = p->interval_max = le16(event + 6);
    p->latency                        = le16(event + 8);
    p->timeout                        = le16(event + 10);
    return true;
}

bool hci_le_parameter_request(const uint8_t *event, size_t length, uint16_t *handle, hci_le_parameters *p)
{
    if(!event_length(event, length, 13) || event[0] != HCI_EV_LE_META || event[2] != HCI_LE_EV_PARAMETER_REQUEST)
        return false;

    *handle         = le16(event + 3) & 0x0FFF;
    p->interval_min = le16(event + 5);
    p->interval_max = le16(event + 7);
    p->latency      = le16(event + 9);
    p->timeout      = le16(event + 11);
    return true;
}

bool hci_buffer_size(const uint8_t *parameters, size_t length, uint16_t *acl_length, uint16_t *acl_packets)
{
    // ACL data packets' length, SCO's, how many ACL packets, how many SCO.
    if(length < 7) return false;

    *acl_length  = le16(parameters);
    *acl_packets = le16(parameters + 3);
    return *acl_length && *acl_packets;
}

bool hci_le_buffer_size(const uint8_t *parameters, size_t length, uint16_t *acl_length, uint16_t *acl_packets)
{
    if(length < 3) return false;

    *acl_length  = le16(parameters);
    *acl_packets = parameters[2];

    if(!*acl_length || !*acl_packets) *acl_length = *acl_packets = 0;

    return true;
}

// ----- Pairing and encryption

static uint32_t le32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

bool hci_pairing_event(const uint8_t *event, size_t length, hci_pairing *out)
{
    if(!event_length(event, length, 3)) return false;

    // Each event's length: its header and parameters (volume 4, part E, 7.7).
    size_t need;

    switch(event[0])
    {
        case HCI_EV_AUTHENTICATION_COMPLETE:
        case HCI_EV_ENCRYPTION_KEY_REFRESH:
            need = 5;
            break;
        case HCI_EV_ENCRYPTION_CHANGE:
            need = 6;
            break;
        case HCI_EV_PIN_CODE_REQUEST:
        case HCI_EV_LINK_KEY_REQUEST:
        case HCI_EV_IO_CAPABILITY_REQUEST:
        case HCI_EV_USER_PASSKEY_REQUEST:
            need = 8;
            break;
        case HCI_EV_SIMPLE_PAIRING_COMPLETE:
        case HCI_EV_KEYPRESS_NOTIFICATION:
            need = 9;
            break;
        case HCI_EV_IO_CAPABILITY_RESPONSE:
            need = 11;
            break;
        case HCI_EV_USER_CONFIRMATION_REQUEST:
        case HCI_EV_USER_PASSKEY_NOTIFICATION:
            need = 12;
            break;
        case HCI_EV_LINK_KEY_NOTIFICATION:
            need = 25;
            break;
        case HCI_EV_LE_META:
            if(event[2] != HCI_LE_EV_LTK_REQUEST) return false;

            need = 15;
            break;
        default:
            return false;
    }

    if(!event_length(event, length, need)) return false;

    for(size_t i = 0; i < sizeof(*out); i++) ((uint8_t *)out)[i] = 0;

    out->code = event[0];

    const uint8_t *p = event + 2;

    switch(event[0])
    {
        case HCI_EV_AUTHENTICATION_COMPLETE:
        case HCI_EV_ENCRYPTION_KEY_REFRESH:
            out->status = p[0];
            out->handle = le16(p + 1) & 0x0FFF;
            break;
        case HCI_EV_ENCRYPTION_CHANGE:
            out->status     = p[0];
            out->handle     = le16(p + 1) & 0x0FFF;
            out->encryption = p[3];
            break;
        case HCI_EV_SIMPLE_PAIRING_COMPLETE:
            out->status = p[0];
            copy(out->address, p + 1, 6);
            break;
        case HCI_EV_LE_META:
            out->code   = HCI_LE_EV_LTK_REQUEST;
            out->handle = le16(p + 1) & 0x0FFF;
            copy(out->rand, p + 3, 8);
            out->ediv = le16(p + 11);
            break;
        default:
            copy(out->address, p, 6);
            break;
    }

    switch(event[0])
    {
        case HCI_EV_IO_CAPABILITY_RESPONSE:
            out->io   = p[6];
            out->oob  = p[7];
            out->auth = p[8];
            break;
        case HCI_EV_USER_CONFIRMATION_REQUEST:
        case HCI_EV_USER_PASSKEY_NOTIFICATION:
            out->value = le32(p + 6);
            break;
        case HCI_EV_KEYPRESS_NOTIFICATION:
            out->keypress = p[6];
            break;
        case HCI_EV_LINK_KEY_NOTIFICATION:
            copy(out->key, p + 6, 16);
            out->key_type = p[22];
            break;
        default:
            break;
    }

    return true;
}

size_t hci_link_key_reply(uint8_t *out, const uint8_t address[6], const uint8_t key[16])
{
    copy(out, address, 6);
    copy(out + 6, key, 16);
    return 22;
}

size_t hci_io_capability_reply(uint8_t *out, const uint8_t address[6], uint8_t io, uint8_t auth)
{
    copy(out, address, 6);
    out[6] = io;
    out[7] = 0;  // No out-of-band data.
    out[8] = auth;
    return 9;
}

size_t hci_passkey_reply(uint8_t *out, const uint8_t address[6], uint32_t passkey)
{
    copy(out, address, 6);
    put16(out + 6, (uint16_t)passkey);
    put16(out + 8, (uint16_t)(passkey >> 16));
    return 10;
}

size_t hci_address_reason(uint8_t *out, const uint8_t address[6], uint8_t reason)
{
    copy(out, address, 6);
    out[6] = reason;
    return 7;
}

size_t hci_le_enable_encryption(uint8_t *out, uint16_t handle, const uint8_t rand[8], uint16_t ediv,
                                const uint8_t ltk[16])
{
    put16(out, handle);
    copy(out + 2, rand, 8);
    put16(out + 10, ediv);
    copy(out + 12, ltk, 16);
    return 28;
}

size_t hci_handle_byte(uint8_t *out, uint16_t handle, uint8_t value)
{
    put16(out, handle);
    out[2] = value;
    return 3;
}

// ----- Synchronous links (D383)

static void put32(uint8_t *p, uint32_t value)
{
    put16(p, (uint16_t)value);
    put16(p + 2, (uint16_t)(value >> 16));
}

bool hci_sco_buffer_size(const uint8_t *parameters, size_t length, uint8_t *sco_length, uint16_t *sco_packets)
{
    if(length < 7) return false;

    *sco_length  = parameters[2];
    *sco_packets = le16(parameters + 5);
    return true;
}

size_t hci_setup_synchronous(uint8_t *out, uint16_t handle, const hci_sco_settings *s)
{
    put16(out, handle);
    put32(out + 2, 8000);
    put32(out + 6, 8000);
    put16(out + 10, s->max_latency);
    put16(out + 12, s->voice_setting);
    out[14] = s->retransmission;
    put16(out + 15, s->packet_types);
    return 17;
}

size_t hci_accept_synchronous(uint8_t *out, const uint8_t address[6], const hci_sco_settings *s)
{
    copy(out, address, 6);
    put32(out + 6, 8000);
    put32(out + 10, 8000);
    put16(out + 14, s->max_latency);
    put16(out + 16, s->voice_setting);
    out[18] = s->retransmission;
    put16(out + 19, s->packet_types);
    return 21;
}

/** A coding format: its ID (volume 4, part E, 7.1.45: 02h CVSD, 03h transparent, 04h linear PCM), no company's. */
static uint8_t *put_format(uint8_t *p, uint8_t id)
{
    p[0] = id;

    for(int i = 1; i < 5; i++) p[i] = 0;

    return p + 5;
}

/** What Enhanced Setup and Enhanced Accept Synchronous Connection share after the handle or the address. */
static size_t enhanced(uint8_t *out, const hci_sco_settings *s, bool transparent)
{
    uint8_t *p = out;

    put32(p, 8000);  // The air's bytes a second, each way.
    put32(p + 4, 8000);
    p = put_format(p + 8, transparent ? 0x03 : 0x02);
    p = put_format(p, transparent ? 0x03 : 0x02);
    put16(p, 60);  // The codec's frame, both ways: mSBC's 60 bytes, and what CVSD's eSCO packets carry.
    put16(p + 2, 60);

    // The host's side: 16-bit linear samples at 8 kHz, 16000 bytes a second, or the transparent stream's 8000.
    put32(p + 4, transparent ? 8000 : 16000);
    put32(p + 8, transparent ? 8000 : 16000);
    p = put_format(p + 12, transparent ? 0x03 : 0x04);
    p = put_format(p, transparent ? 0x03 : 0x04);
    put16(p, transparent ? 8 : 16);  // Bits of a coded sample.
    put16(p + 2, transparent ? 8 : 16);
    p[4]  = transparent ? 0 : 2;  // PCM's format: two's complement.
    p[5]  = transparent ? 0 : 2;
    p[6]  = 0;  // The sample's most significant bit at bit 0 of its bits.
    p[7]  = 0;
    p[8]  = 0;  // Over HCI.
    p[9]  = 0;
    p[10] = 0;  // Transport unit size: not for HCI.
    p[11] = 0;
    put16(p + 12, s->max_latency);
    put16(p + 14, s->packet_types);
    p[16] = s->retransmission;
    return (size_t)(p + 17 - out);
}

size_t hci_enhanced_setup_synchronous(uint8_t *out, uint16_t handle, const hci_sco_settings *s, bool transparent)
{
    put16(out, handle);
    return 2 + enhanced(out + 2, s, transparent);
}

size_t hci_enhanced_accept_synchronous(uint8_t *out, const uint8_t address[6], const hci_sco_settings *s,
                                       bool transparent)
{
    copy(out, address, 6);
    return 6 + enhanced(out + 6, s, transparent);
}

bool hci_sync_connection_event(const uint8_t *event, size_t length, hci_sync_connection *out)
{
    if(length < HCI_EVENT_HEADER) return false;

    *out = (hci_sync_connection){0};

    if(event[0] == HCI_EV_SYNC_CONNECTION_COMPLETE && event_length(event, length, HCI_EVENT_HEADER + 17))
    {
        const uint8_t *p = event + HCI_EVENT_HEADER;

        out->status = p[0];
        out->handle = le16(p + 1) & 0x0FFF;
        copy(out->address, p + 3, 6);
        out->link_type = p[9];
        out->interval  = p[10];
        out->window    = p[11];
        out->rx_length = le16(p + 12);
        out->tx_length = le16(p + 14);
        out->air_mode  = p[16];
        return true;
    }

    if(event[0] == HCI_EV_SYNC_CONNECTION_CHANGED && event_length(event, length, HCI_EVENT_HEADER + 9))
    {
        const uint8_t *p = event + HCI_EVENT_HEADER;

        out->status    = p[0];
        out->handle    = le16(p + 1) & 0x0FFF;
        out->interval  = p[3];
        out->window    = p[4];
        out->rx_length = le16(p + 5);
        out->tx_length = le16(p + 7);
        out->changed   = true;
        return true;
    }

    return false;
}

bool hci_sco_parse(const uint8_t *packet, size_t length, uint16_t *handle, uint8_t *status, const uint8_t **data,
                   size_t *data_length)
{
    if(length < HCI_SCO_HEADER || length < (size_t)HCI_SCO_HEADER + packet[2]) return false;

    *handle      = le16(packet) & 0x0FFF;
    *status      = (uint8_t)(packet[1] >> 4 & 3);
    *data        = packet + HCI_SCO_HEADER;
    *data_length = packet[2];
    return true;
}

size_t hci_sco_header(uint8_t *out, uint16_t handle, uint8_t length)
{
    put16(out, handle & 0x0FFF);
    out[2] = length;
    return HCI_SCO_HEADER;
}