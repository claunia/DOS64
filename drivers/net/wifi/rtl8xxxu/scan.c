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
 * @file scan.c
 * @brief RTL8XXXU.SYS's scan: the networks heard in beacons and probe responses, channel by channel.
 *
 * Written from IEEE 802.11-2020: a management frame's header (9.3.3), the fixed fields of beacons and probe responses
 * (9.3.3.2, 9.3.3.10) and their elements: SSID (9.4.2.2), DS Parameter Set (9.4.2.4), RSNE (9.4.2.24), HT Operation
 * (9.4.2.56), and WPA's vendor element. To move into the kernel's 802.11 layer.
 */

#include <string.h>

#include "scan.h"

#define TYPE_MANAGEMENT        0
#define SUBTYPE_PROBE_RESPONSE 5
#define SUBTYPE_BEACON         8

#define FC1_ORDER 0x80  ///< In a management frame of an HT station, the HT Control field follows the header.

#define CAPABILITY_PRIVACY 0x0010

#define ELEMENT_SSID          0
#define ELEMENT_DS_PARAMETERS 3
#define ELEMENT_RSN           48
#define ELEMENT_HT_OPERATION  61
#define ELEMENT_VENDOR        221

#define AKM_SAE 8  ///< 00-0F-AC:8, WPA3-Personal.

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

/** The security an RSN element tells: WPA3 when one of its key managements is SAE, else WPA2. */
static wifi_security rsn_security(const uint8_t *e, uint8_t length)
{
    // Version (2), group cipher (4), pairwise ciphers (2 + 4 each), key managements (2 + 4 each).
    if(length < 8) return WIFI_SECURITY_WPA2;

    size_t   at        = 6;
    unsigned pairwise  = le16(e + at);
    size_t   akm_count = at + 2 + (size_t)pairwise * 4;

    if(akm_count + 2 > length) return WIFI_SECURITY_WPA2;

    unsigned akms = le16(e + akm_count);

    for(unsigned i = 0; i < akms; i++)
    {
        size_t s = akm_count + 2 + (size_t)i * 4;

        if(s + 4 > length) break;
        if(e[s] == 0x00 && e[s + 1] == 0x0F && e[s + 2] == 0xAC && e[s + 3] == AKM_SAE) return WIFI_SECURITY_WPA3;
    }

    return WIFI_SECURITY_WPA2;
}

bool wifi_parse_beacon(const uint8_t *frame, size_t length, wifi_beacon *beacon)
{
    memset(beacon, 0, sizeof(*beacon));

    if(length < 24) return false;

    unsigned type    = (frame[0] >> 2) & 0x3;
    unsigned subtype = frame[0] >> 4;

    if(type != TYPE_MANAGEMENT || (subtype != SUBTYPE_BEACON && subtype != SUBTYPE_PROBE_RESPONSE)) return false;

    size_t header = frame[1] & FC1_ORDER ? 28 : 24;

    // Timestamp (8), beacon interval (2), capabilities (2).
    if(length < header + 12) return false;

    beacon->bssid          = frame + 16;
    beacon->probe_response = subtype == SUBTYPE_PROBE_RESPONSE;
    beacon->interval       = le16(frame + header + 8);
    beacon->capabilities   = le16(frame + header + 10);

    bool wpa = false, rsn = false;

    for(size_t at = header + 12; at + 2 <= length;)
    {
        uint8_t        id = frame[at], n = frame[at + 1];
        const uint8_t *e = frame + at + 2;

        if(at + 2 + n > length) break;

        switch(id)
        {
            case ELEMENT_SSID:
                if(n <= 32 && !beacon->ssid)
                {
                    beacon->ssid        = e;
                    beacon->ssid_length = n;
                }
                break;
            case ELEMENT_DS_PARAMETERS:
                if(n >= 1) beacon->channel = e[0];
                break;
            case ELEMENT_HT_OPERATION:
                if(n >= 1 && !beacon->channel) beacon->channel = e[0];
                break;
            case ELEMENT_RSN:
                if(!rsn) beacon->security = rsn_security(e, n);
                rsn = true;
                break;
            case ELEMENT_VENDOR:
                // WPA's: Microsoft's OUI, type 1.
                if(n >= 4 && e[0] == 0x00 && e[1] == 0x50 && e[2] == 0xF2 && e[3] == 0x01) wpa = true;
                break;
            default:
                break;
        }

        at += 2 + (size_t)n;
    }

    if(!rsn)
        beacon->security = wpa                                         ? WIFI_SECURITY_WPA
                           : beacon->capabilities & CAPABILITY_PRIVACY ? WIFI_SECURITY_WEP
                                                                       : WIFI_SECURITY_OPEN;

    return true;
}

void wifi_scan_start(wifi_scan *scan, uint8_t first, uint8_t last)
{
    memset(scan, 0, sizeof(*scan));
    scan->first   = first;
    scan->last    = last;
    scan->channel = first;
}

/** Whether an SSID is hidden: empty, or all zeros. */
static bool hidden(const uint8_t *ssid, uint8_t length)
{
    for(uint8_t i = 0; ssid && i < length; i++)
        if(ssid[i]) return false;

    return true;
}

int wifi_scan_add(wifi_scan *scan, const uint8_t *frame, size_t length, bool rssi_known, int8_t rssi)
{
    wifi_beacon b;

    if(!wifi_parse_beacon(frame, length, &b)) return WIFI_SCAN_NOT_BEACON;

    uint8_t channel = b.channel >= 1 && b.channel <= WIFI_CHANNELS ? b.channel : scan->channel;

    scan->dwell_beacons++;

    if(channel >= 1 && channel <= WIFI_CHANNELS) scan->channel_beacons[channel]++;

    wifi_network *n = NULL;
    int           index;

    for(unsigned i = 0; i < scan->count && !n; i++)
        if(!memcmp(scan->networks[i].bssid, b.bssid, 6)) n = &scan->networks[i];

    if(n)
        index = WIFI_SCAN_KNOWN;
    else if(scan->count == WIFI_SCAN_NETWORKS)
        return WIFI_SCAN_FULL;
    else
    {
        index = (int)scan->count++;
        n     = &scan->networks[index];
        memset(n, 0, sizeof(*n));
        memcpy(n->bssid, b.bssid, 6);
    }

    n->beacons++;
    n->channel  = channel;
    n->security = b.security;

    // A hidden network may give its name in a probe response.
    if(!hidden(b.ssid, b.ssid_length))
    {
        memcpy(n->ssid, b.ssid, b.ssid_length);
        n->ssid[b.ssid_length] = 0;
        n->ssid_length         = b.ssid_length;
    }

    if(rssi_known && (!n->rssi_known || rssi > n->rssi))
    {
        n->rssi       = rssi;
        n->rssi_known = true;
    }

    return index;
}

uint8_t wifi_scan_next(wifi_scan *scan)
{
    scan->dwell_frames  = 0;
    scan->dwell_beacons = 0;

    if(scan->done || scan->channel >= scan->last)
    {
        scan->done = true;
        return 0;
    }

    return ++scan->channel;
}

uint8_t wifi_scan_best_channel(const wifi_scan *scan)
{
    uint8_t best = 0;

    for(uint8_t c = 1; c <= WIFI_CHANNELS; c++)
        if(scan->channel_beacons[c] > (best ? scan->channel_beacons[best] : 0)) best = c;

    return best;
}

unsigned wifi_channel_mhz(unsigned channel)
{
    if(channel == 14) return 2484;
    if(channel >= 1 && channel <= 13) return 2407 + 5 * channel;

    return 0;
}

const char *wifi_security_name(wifi_security security)
{
    switch(security)
    {
        case WIFI_SECURITY_WEP:
            return "WEP";
        case WIFI_SECURITY_WPA:
            return "WPA";
        case WIFI_SECURITY_WPA2:
            return "WPA2";
        case WIFI_SECURITY_WPA3:
            return "WPA3";
        default:
            return "open";
    }
}

void wifi_printable_ssid(const wifi_network *network, char *out, size_t size)
{
    if(!size) return;

    static const char none[] = "(hidden)";

    const char *from   = network->ssid_length ? network->ssid : none;
    size_t      length = network->ssid_length ? network->ssid_length : sizeof(none) - 1;
    size_t      i      = 0;

    for(; i < length && i + 1 < size; i++)
    {
        char c = from[i];

        out[i] = c >= 0x20 && c <= 0x7E ? c : '?';
    }

    out[i] = 0;
}