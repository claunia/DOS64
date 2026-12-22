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
    size_t header = r->type == HCI_EVENT_PACKET ? HCI_EVENT_HEADER : HCI_ACL_HEADER;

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
                size_t total = header + (r->type == HCI_EVENT_PACKET ? r->buffer[1] : le16(r->buffer + 2));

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