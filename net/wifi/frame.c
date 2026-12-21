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
 * @file frame.c
 * @brief The 802.11 layer's management frames: beacons and probe responses read, probe requests built.
 *
 * Written from IEEE 802.11-2020: a management frame's header (9.3.3), the fixed fields of beacons and probe responses
 * (9.3.3.2, 9.3.3.10), the probe request (9.3.3.9) and the elements: SSID (9.4.2.2), Supported Rates and Extended
 * Supported Rates (9.4.2.3, 9.4.2.12), DS Parameter Set (9.4.2.4), RSNE (9.4.2.24) and its AKM suites (Table 9-151),
 * HT Capabilities (9.4.2.55), HT Operation (9.4.2.56), and WPA's vendor element, Wi-Fi Alliance's.
 */

#include <base/string.h>
#include <net/wifi.h>

#define TYPE_MANAGEMENT        0
#define SUBTYPE_PROBE_REQUEST  4
#define SUBTYPE_PROBE_RESPONSE 5
#define SUBTYPE_BEACON         8

#define FC1_ORDER 0x80  ///< In a management frame of an HT station, the HT Control field follows the header.

#define CAPABILITY_PRIVACY 0x0010

#define ELEMENT_SSID             0
#define ELEMENT_RATES            1
#define ELEMENT_DS_PARAMETERS    3
#define ELEMENT_HT_CAPABILITIES  45
#define ELEMENT_RSN              48
#define ELEMENT_EXTENDED_RATES   50
#define ELEMENT_HT_OPERATION     61
#define ELEMENT_VENDOR           221
#define RATES_IN_SUPPORTED_RATES 8  ///< Those past the eighth go in Extended Supported Rates.

const uint8_t wifi_rates_bg[12] = {2, 4, 11, 22, 12, 18, 24, 36, 48, 72, 96, 108};

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

/** The security an AKM suite of the RSN element, 00-0F-AC:n, or of WPA's, 00-50-F2:n, tells. */
static uint16_t akm_security(const uint8_t *suite, bool rsn)
{
    static const uint8_t ieee[3] = {0x00, 0x0F, 0xAC}, wfa[3] = {0x00, 0x50, 0xF2};

    if(base_memcmp(suite, rsn ? ieee : wfa, 3)) return 0;

    switch(suite[3])
    {
        case 1:   // 802.1X.
        case 3:   // FT over 802.1X.
        case 5:   // 802.1X with SHA-256.
        case 11:  // Suite B.
        case 12:  // Suite B, 192 bits.
        case 13:  // FT over 802.1X with SHA-384.
            return DOS64_WIFI_SECURITY_ENTERPRISE;
        case 2:  // PSK.
        case 4:  // FT with PSK, RSN's.
        case 6:  // PSK with SHA-256, RSN's.
            return rsn || suite[3] == 2 ? DOS64_WIFI_SECURITY_PSK : 0;
        case 8:   // SAE.
        case 9:   // FT with SAE.
        case 24:  // SAE with any group.
        case 25:  // FT with SAE, any group.
            return rsn ? DOS64_WIFI_SECURITY_SAE : 0;
        default:
            return 0;
    }
}

/**
 * The key managements an RSN element, or WPA's after its OUI and type, gives: version (2), group cipher (4), pairwise
 * ciphers (2 + 4 each), key managements (2 + 4 each). Without the key managements, the default, 802.1X.
 */
static uint16_t key_management(const uint8_t *e, size_t length, bool rsn)
{
    if(length < 8) return DOS64_WIFI_SECURITY_ENTERPRISE;

    size_t at = 6 + 2 + (size_t)le16(e + 6) * 4;

    if(at + 2 > length) return DOS64_WIFI_SECURITY_ENTERPRISE;

    unsigned akms     = le16(e + at);
    uint16_t security = 0;

    for(unsigned i = 0; i < akms; i++)
    {
        size_t s = at + 2 + (size_t)i * 4;

        if(s + 4 > length) break;

        security |= akm_security(e + s, rsn);
    }

    return security;
}

/** Adds the rates of a Supported Rates or Extended Supported Rates element. */
static void add_rates(wifi_beacon *beacon, const uint8_t *e, uint8_t n)
{
    for(uint8_t i = 0; i < n && beacon->rate_count < WIFI_RATES_MAX; i++)
        if(e[i] & 0x7F) beacon->rates[beacon->rate_count++] = e[i];
}

bool wifi_parse_beacon(const uint8_t *frame, size_t length, wifi_beacon *beacon)
{
    base_memset(beacon, 0, sizeof(*beacon));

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

    uint16_t wpa = 0, rsn = 0;
    bool     has_wpa = false, has_rsn = false;

    for(size_t at = header + 12; at + 2 <= length;)
    {
        uint8_t        id = frame[at], n = frame[at + 1];
        const uint8_t *e = frame + at + 2;

        if(at + 2 + n > length) break;

        switch(id)
        {
            case ELEMENT_SSID:
                if(n <= WIFI_SSID_MAX && !beacon->ssid)
                {
                    beacon->ssid        = e;
                    beacon->ssid_length = n;
                }
                break;
            case ELEMENT_RATES:
            case ELEMENT_EXTENDED_RATES:
                add_rates(beacon, e, n);
                break;
            case ELEMENT_DS_PARAMETERS:
                if(n >= 1) beacon->channel = e[0];
                break;
            case ELEMENT_HT_CAPABILITIES:
                beacon->ht = true;
                break;
            case ELEMENT_HT_OPERATION:
                if(n >= 1 && !beacon->channel) beacon->channel = e[0];
                break;
            case ELEMENT_RSN:
                if(!has_rsn) rsn = key_management(e, n, true);
                has_rsn = true;
                break;
            case ELEMENT_VENDOR:
                // WPA's: Wi-Fi Alliance's (formerly Microsoft's) OUI, type 1.
                if(n >= 4 && e[0] == 0x00 && e[1] == 0x50 && e[2] == 0xF2 && e[3] == 0x01 && !has_wpa)
                {
                    wpa     = key_management(e + 4, n - 4u, false);
                    has_wpa = true;
                }
                break;
            default:
                break;
        }

        at += 2 + (size_t)n;
    }

    // A hidden network's SSID is empty, or as long as its name and all zeros.
    beacon->hidden = true;

    for(uint8_t i = 0; beacon->ssid && i < beacon->ssid_length; i++)
        if(beacon->ssid[i]) beacon->hidden = false;

    if(has_rsn) beacon->security |= DOS64_WIFI_SECURITY_RSN | rsn;
    if(has_wpa) beacon->security |= DOS64_WIFI_SECURITY_WPA | wpa;

    if(!has_rsn && !has_wpa && beacon->capabilities & CAPABILITY_PRIVACY) beacon->security = DOS64_WIFI_SECURITY_WEP;

    return true;
}

size_t wifi_probe_request(uint8_t *frame, size_t size, const uint8_t mac[6], uint16_t sequence, const uint8_t *ssid,
                          uint8_t ssid_length, const uint8_t *rates, unsigned rate_count, uint8_t channel)
{
    if(!ssid) ssid_length = 0;

    if(ssid_length > WIFI_SSID_MAX) return 0;

    if(rate_count > WIFI_RATES_MAX) rate_count = WIFI_RATES_MAX;

    unsigned supported = rate_count < RATES_IN_SUPPORTED_RATES ? rate_count : RATES_IN_SUPPORTED_RATES;
    unsigned extended  = rate_count - supported;
    size_t   length    = 24 + 2 + ssid_length + 2 + supported + (extended ? 2 + extended : 0) + (channel ? 3 : 0);

    if(length > size) return 0;

    size_t at = 0;

    // Frame control: a management frame, a probe request; no duration.
    frame[at++] = SUBTYPE_PROBE_REQUEST << 4 | TYPE_MANAGEMENT << 2;
    frame[at++] = 0;
    frame[at++] = 0;
    frame[at++] = 0;

    // To everyone, from the device, of any network.
    base_memset(frame + at, 0xFF, 6);
    base_memcpy(frame + at + 6, mac, 6);
    base_memset(frame + at + 12, 0xFF, 6);
    at += 18;

    // The sequence number, above the fragment number.
    frame[at++] = (uint8_t)(sequence << 4);
    frame[at++] = (uint8_t)(sequence >> 4);

    frame[at++] = ELEMENT_SSID;
    frame[at++] = ssid_length;

    if(ssid_length) base_memcpy(frame + at, ssid, ssid_length);

    at += ssid_length;

    frame[at++] = ELEMENT_RATES;
    frame[at++] = (uint8_t)supported;

    for(unsigned i = 0; i < supported; i++) frame[at++] = rates[i];

    if(extended)
    {
        frame[at++] = ELEMENT_EXTENDED_RATES;
        frame[at++] = (uint8_t)extended;

        for(unsigned i = 0; i < extended; i++) frame[at++] = rates[supported + i];
    }

    if(channel)
    {
        frame[at++] = ELEMENT_DS_PARAMETERS;
        frame[at++] = 1;
        frame[at++] = channel;
    }

    return at;
}

unsigned wifi_channel_mhz(unsigned channel)
{
    if(channel == 14) return 2484;
    if(channel >= 1 && channel <= 13) return 2407 + 5 * channel;

    return 0;
}

const char *wifi_security_name(uint16_t security)
{
    if(security & DOS64_WIFI_SECURITY_RSN)
    {
        if(security & DOS64_WIFI_SECURITY_ENTERPRISE) return "WPA2-Enterprise";
        if(security & DOS64_WIFI_SECURITY_SAE) return security & DOS64_WIFI_SECURITY_PSK ? "WPA2/WPA3" : "WPA3";

        return "WPA2";
    }

    if(security & DOS64_WIFI_SECURITY_WPA) return security & DOS64_WIFI_SECURITY_ENTERPRISE ? "WPA-Enterprise" : "WPA";

    return security & DOS64_WIFI_SECURITY_WEP ? "WEP" : "open";
}

void wifi_printable_ssid(const uint8_t *ssid, uint8_t length, char *out, size_t size)
{
    if(!size) return;

    static const char none[] = "(hidden)";

    const char *from = length ? (const char *)ssid : none;
    size_t      n    = length ? length : sizeof(none) - 1;
    size_t      i    = 0;

    for(; i < n && i + 1 < size; i++)
    {
        char c = from[i];

        out[i] = c >= 0x20 && c <= 0x7E ? c : '?';
    }

    out[i] = 0;
}