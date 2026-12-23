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
 * @file discover.c
 * @brief What DOS64 says of itself while it can be found (D387): the local name, the extended inquiry response, the
 * advertising and scan response data and the advertising parameters.
 */

#include "discover.h"

static void fill(uint8_t *out, size_t length)
{
    for(size_t i = 0; i < length; i++) out[i] = 0;
}

/** The bytes of @p name that fit in @p room, cut before a character that would not fit whole. */
static size_t fitting(const char *name, size_t room, bool *whole)
{
    size_t length = 0;

    while(name[length]) length++;

    *whole = length <= room;

    if(*whole) return length;

    // A UTF-8 continuation byte (10xxxxxx) is not where a character starts.
    length = room;

    while(length && ((uint8_t)name[length] & 0xC0) == 0x80) length--;

    return length;
}

/** Appends a structure of @p type and @p length bytes of @p data at @p at: the next position. */
static size_t structure(uint8_t *out, size_t at, uint8_t type, const void *data, size_t length)
{
    const uint8_t *d = data;

    out[at++] = (uint8_t)(length + 1);
    out[at++] = type;

    for(size_t i = 0; i < length; i++) out[at++] = d[i];

    return at;
}

/** The name as a structure in what is left of @p size bytes from @p at: complete when it fits, else shortened. */
static size_t name_structure(uint8_t *out, size_t at, size_t size, const char *name)
{
    bool   whole;
    size_t length;

    if(at + 2 > size) return at;

    length = fitting(name, size - at - 2, &whole);

    if(!length) return at;

    return structure(out, at, whole ? BT_AD_COMPLETE_NAME : BT_AD_SHORT_NAME, name, length);
}

void bt_discover_local_name(const char *name, uint8_t out[BT_LOCAL_NAME_SIZE])
{
    bool   whole;
    size_t length = fitting(name, BT_LOCAL_NAME_SIZE, &whole);

    fill(out, BT_LOCAL_NAME_SIZE);

    for(size_t i = 0; i < length; i++) out[i] = (uint8_t)name[i];
}

size_t bt_discover_eir(const char *name, uint8_t out[BT_EIR_SIZE])
{
    fill(out, BT_EIR_SIZE);
    return name_structure(out, 0, BT_EIR_SIZE, name);
}

size_t bt_discover_advertising(const char *name, bool bredr, uint8_t out[BT_ADVERTISING_SIZE])
{
    const uint8_t flags         = (uint8_t)(BT_AD_GENERAL_DISCOVERABLE | (bredr ? 0 : BT_AD_NO_BREDR));
    const uint8_t appearance[2] = {(uint8_t)BT_DISCOVER_APPEARANCE, (uint8_t)(BT_DISCOVER_APPEARANCE >> 8)};
    size_t        at;

    fill(out, BT_ADVERTISING_SIZE);
    at = structure(out, 0, BT_AD_FLAGS, &flags, 1);
    at = structure(out, at, BT_AD_APPEARANCE, appearance, 2);
    return name_structure(out, at, BT_ADVERTISING_SIZE, name);
}

size_t bt_discover_scan_response(const char *name, uint8_t out[BT_ADVERTISING_SIZE])
{
    fill(out, BT_ADVERTISING_SIZE);
    return name_structure(out, 0, BT_ADVERTISING_SIZE, name);
}

void bt_discover_advertising_parameters(uint8_t out[BT_ADVERTISING_PARAM])
{
    // Intervals in 0.625 ms: 0x00A0 is 100 ms, 0x00F0 150 ms.
    const uint8_t parameters[BT_ADVERTISING_PARAM] = {
        0xA0, 0x00,                          // Advertising_Interval_Min.
        0xF0, 0x00,                          // Advertising_Interval_Max.
        0x00,                                // ADV_IND: connectable and scannable undirected.
        0x00,                                // Own_Address_Type: public.
        0x00,                                // Peer_Address_Type: unused.
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00,  // Peer_Address: unused.
        0x07,                                // Advertising_Channel_Map: 37, 38 and 39.
        0x00,                                // Advertising_Filter_Policy: anyone scans and connects.
    };

    for(int i = 0; i < BT_ADVERTISING_PARAM; i++) out[i] = parameters[i];
}