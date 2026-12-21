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
 * @brief The 802.11 layer's management frames: beacons and probe responses read, probe requests built, and a
 * station's authentication, SAE, association, deauthentication and SA Query frames, with the RSN element.
 *
 * Written from IEEE 802.11-2020: a management frame's header (9.3.3), the fixed fields of beacons and probe responses
 * (9.3.3.2, 9.3.3.10), the probe request (9.3.3.9), authentication (9.3.3.12) with SAE's commit and confirm (Table
 * 9-41), association request and response (9.3.3.6, 9.3.3.7), deauthentication and disassociation (9.3.3.13,
 * 9.3.3.5), the SA Query action (9.6.9), and the elements: SSID (9.4.2.2), Supported Rates and Extended Supported Rates
 * (9.4.2.3, 9.4.2.12) with their BSS membership selectors (Table 9-80), DS Parameter Set (9.4.2.4), ERP (9.4.2.11),
 * RSNE (9.4.2.24)
 * and its cipher and AKM suites (Tables 9-149, 9-151), RSNXE (9.4.2.241), HT Capabilities (9.4.2.55), HT Operation
 * (9.4.2.56), TIM (9.4.2.5), and the vendor elements of Wi-Fi Alliance: WPA's, and WMM's Information and Parameter
 * elements (WMM's specification 2.2.1 and 2.2.2, the QoS of IEEE 802.11-2020's EDCA, 10.2.3.2). A station's 802.11n
 * frames: the HT Capabilities element of its association request, WMM's Information element, the Block Ack
 * action's ADDBA request and response and its DELBA (9.6.4.2 to 9.6.4.4), and the Block Ack Request read (9.3.1.7).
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
#define ELEMENT_TIM              5
#define ELEMENT_ERP              42
#define ELEMENT_HT_CAPABILITIES  45
#define ELEMENT_RSN              48
#define ELEMENT_EXTENDED_RATES   50
#define ELEMENT_HT_OPERATION     61
#define ELEMENT_VHT_CAPABILITIES 191
#define ELEMENT_VHT_OPERATION    192
#define ELEMENT_VENDOR           221
#define ELEMENT_RNR              201  ///< Reduced Neighbor Report.
#define ELEMENT_RSNX             244
#define ELEMENT_EXTENSION        255
#define EXTENSION_HE_CAP         35  ///< The Element ID Extensions: HE Capabilities,
#define EXTENSION_HE_OP          36  ///< HE Operation,
#define EXTENSION_HE_6GHZ        59  ///< HE 6 GHz Band Capabilities,
#define EXTENSION_TOKEN          93  ///< and the Anti-Clogging Token Container.
#define RATES_IN_SUPPORTED_RATES 8   ///< Those past the eighth go in Extended Supported Rates.

const uint8_t wifi_rates_bg[12] = {2, 4, 11, 22, 12, 18, 24, 36, 48, 72, 96, 108};

// clang-format off
const wifi_edca wifi_edca_default[WIFI_ACS] = {
    {3, 4, 10, false,  0},  // Best effort.
    {7, 4, 10, false,  0},  // Background.
    {2, 3,  4, false, 94},  // Video: 3.008 ms.
    {2, 2,  3, false, 47},  // Voice: 1.504 ms.
};
// clang-format on

static const uint8_t wfa[3] = {0x00, 0x50, 0xF2};  ///< Wi-Fi Alliance's OUI, formerly Microsoft's.

#define WFA_WPA         1  ///< Its vendor element types: WPA's,
#define WFA_WMM         2  ///< and WMM's, whose subtypes are:
#define WMM_INFORMATION 0
#define WMM_PARAMETER   1

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static void put_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

/** The security an AKM suite of the RSN element, 00-0F-AC:n, or of WPA's, 00-50-F2:n, tells. */
static uint16_t akm_security(const uint8_t *suite, bool rsn)
{
    static const uint8_t ieee[3] = {0x00, 0x0F, 0xAC};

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

/**
 * Reads WMM's Parameter element, from its OUI, of @p n bytes: OUI (3), type, subtype, version, QoS Info, a reserved
 * byte, then four AC Parameter Records of ACI/AIFSN, ECWmin/ECWmax and the TXOP limit. False when it is too short.
 */
static bool wmm_parameters(const uint8_t *e, size_t n, wifi_edca edca[WIFI_ACS])
{
    if(n < 8 + 4 * WIFI_ACS) return false;

    for(unsigned i = 0; i < WIFI_ACS; i++)
    {
        const uint8_t *r   = e + 8 + 4 * i;
        unsigned       aci = (r[0] >> 5) & 3;

        edca[aci].aifsn   = r[0] & 0x0F;
        edca[aci].acm     = (r[0] & 0x10) != 0;
        edca[aci].ecw_min = r[1] & 0x0F;
        edca[aci].ecw_max = r[1] >> 4;
        edca[aci].txop    = le16(r + 2);
    }

    return true;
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
    bool     has_wpa = false, has_rsn = false, has_wmm_parameters = false;

    base_memcpy(beacon->edca, wifi_edca_default, sizeof(beacon->edca));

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
            case ELEMENT_TIM:
                // DTIM count, DTIM period, the bitmap.
                if(n >= 2) beacon->dtim_period = e[1];
                break;
            case ELEMENT_ERP:
                // One byte: stations of 802.11b present, protection asked for, long preambles alone.
                if(n >= 1)
                {
                    beacon->erp_valid = true;
                    beacon->erp       = e[0];
                }

                break;
            case ELEMENT_HT_CAPABILITIES:
                beacon->ht = true;

                if(n >= WIFI_HT_CAP && !beacon->ht_cap) beacon->ht_cap = e;
                break;
            case ELEMENT_HT_OPERATION:
                if(n >= 1 && !beacon->channel) beacon->channel = e[0];

                if(n >= WIFI_HT_OP && !beacon->ht_op) beacon->ht_op = e;
                break;
            case ELEMENT_VHT_CAPABILITIES:
                if(n >= WIFI_VHT_CAP && !beacon->vht_cap) beacon->vht_cap = e;
                break;
            case ELEMENT_VHT_OPERATION:
                if(n >= WIFI_VHT_OP && !beacon->vht_op) beacon->vht_op = e;
                break;
            case ELEMENT_RSN:
                if(!has_rsn)
                {
                    rsn                = key_management(e, n, true);
                    beacon->rsn        = frame + at;
                    beacon->rsn_length = (uint8_t)(2 + n < 255 ? 2 + n : 255);
                }

                has_rsn = true;
                break;
            case ELEMENT_RSNX:
                if(!beacon->rsnx)
                {
                    beacon->rsnx        = frame + at;
                    beacon->rsnx_length = (uint8_t)(2 + n < 255 ? 2 + n : 255);
                }
                break;
            case ELEMENT_RNR:
                if(!beacon->rnr)
                {
                    beacon->rnr        = e;
                    beacon->rnr_length = n;
                }
                break;
            case ELEMENT_EXTENSION:
                // 802.11ax's: the body after the Element ID Extension.
                if(n >= 1 && e[0] == EXTENSION_HE_CAP && !beacon->he_cap)
                {
                    beacon->he_cap        = e + 1;
                    beacon->he_cap_length = (uint8_t)(n - 1);
                }
                else if(n >= 1 && e[0] == EXTENSION_HE_OP && !beacon->he_op)
                {
                    beacon->he_op        = e + 1;
                    beacon->he_op_length = (uint8_t)(n - 1);
                }
                else if(n >= 3 && e[0] == EXTENSION_HE_6GHZ)
                    beacon->he_6ghz = le16(e + 1);
                break;
            case ELEMENT_VENDOR:
                if(n < 4 || base_memcmp(e, wfa, 3)) break;

                // WPA's: Wi-Fi Alliance's OUI, type 1.
                if(e[3] == WFA_WPA && !has_wpa)
                {
                    wpa     = key_management(e + 4, n - 4u, false);
                    has_wpa = true;
                }

                // WMM's, type 2: its Information element, or its Parameter element with the EDCA parameters.
                if(e[3] == WFA_WMM && n >= 7 && (e[4] == WMM_INFORMATION || e[4] == WMM_PARAMETER) && e[5] == 1)
                {
                    beacon->wmm = true;

                    if(e[4] == WMM_PARAMETER && !has_wmm_parameters)
                        has_wmm_parameters = wmm_parameters(e, n, beacon->edca);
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

unsigned wifi_beacon_mhz(const wifi_beacon *beacon, unsigned heard_mhz)
{
    unsigned band = wifi_band(heard_mhz);

    // A 6 GHz network has no DS Parameter Set nor HT Operation: its primary channel is its HE Operation's.
    if(band == WIFI_BAND_6GHZ)
    {
        wifi_he_op op;

        if(beacon->he_op && wifi_he_op_parse(beacon->he_op, beacon->he_op_length, &op) && op.six &&
           wifi_mhz(WIFI_BAND_6GHZ, op.primary))
            return wifi_mhz(WIFI_BAND_6GHZ, op.primary);

        return heard_mhz;
    }

    unsigned mhz = beacon->channel ? wifi_mhz(band, beacon->channel) : 0;

    return mhz ? mhz : heard_mhz;
}

unsigned wifi_band_rates(unsigned mhz, const uint8_t *rates, unsigned count, uint8_t out[WIFI_RATES_MAX])
{
    unsigned n   = 0;
    bool     cck = wifi_band(mhz) != WIFI_BAND_5GHZ && wifi_band(mhz) != WIFI_BAND_6GHZ;

    for(unsigned i = 0; i < count && n < WIFI_RATES_MAX; i++)
    {
        uint8_t r = rates[i] & 0x7F;

        if(cck || (r != 2 && r != 4 && r != 11 && r != 22)) out[n++] = rates[i];
    }

    // A device with channels there has OFDM, whatever its list says: 802.11a's eight rates, all it must have of them.
    if(!cck && n == 0)
        for(unsigned i = 4; i < sizeof(wifi_rates_bg); i++) out[n++] = wifi_rates_bg[i];

    return n;
}

size_t wifi_probe_request(uint8_t *frame, size_t size, const uint8_t mac[6], uint16_t sequence, const uint8_t *ssid,
                          uint8_t ssid_length, const uint8_t *rates, unsigned rate_count, uint8_t channel,
                          const uint8_t *extra, size_t extra_length)
{
    if(!extra) extra_length = 0;

    if(!ssid) ssid_length = 0;

    if(ssid_length > WIFI_SSID_MAX) return 0;

    if(rate_count > WIFI_RATES_MAX) rate_count = WIFI_RATES_MAX;

    unsigned supported = rate_count < RATES_IN_SUPPORTED_RATES ? rate_count : RATES_IN_SUPPORTED_RATES;
    unsigned extended  = rate_count - supported;
    size_t   length =
        24 + 2 + ssid_length + 2 + supported + (extended ? 2 + extended : 0) + (channel ? 3 : 0) + extra_length;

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

    if(extra_length)
    {
        base_memcpy(frame + at, extra, extra_length);
        at += extra_length;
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

bool wifi_parse_mgmt(const uint8_t *frame, size_t length, wifi_mgmt *mgmt)
{
    base_memset(mgmt, 0, sizeof(*mgmt));

    if(length < 24 || ((frame[0] >> 2) & 0x3) != TYPE_MANAGEMENT) return false;

    size_t at = frame[1] & FC1_ORDER ? 28 : 24;

    mgmt->subtype = frame[0] >> 4;
    mgmt->da      = frame + 4;
    mgmt->sa      = frame + 10;
    mgmt->bssid   = frame + 16;

    size_t fixed;

    switch(mgmt->subtype)
    {
        case WIFI_SUBTYPE_AUTH:
            // Algorithm, transaction sequence number, status.
            if(length < at + 6) return false;

            mgmt->algorithm = le16(frame + at);
            mgmt->sequence  = le16(frame + at + 2);
            mgmt->status    = le16(frame + at + 4);
            fixed           = 6;
            break;
        case WIFI_SUBTYPE_ASSOC_RESPONSE:
            // Capabilities, status, association ID.
            if(length < at + 6) return false;

            mgmt->capabilities = le16(frame + at);
            mgmt->status       = le16(frame + at + 2);
            mgmt->aid          = le16(frame + at + 4) & 0x3FFF;
            fixed              = 6;
            break;
        case WIFI_SUBTYPE_DEAUTH:
        case WIFI_SUBTYPE_DISASSOC:
            if(length < at + 2) return false;

            mgmt->reason = le16(frame + at);
            fixed        = 2;
            break;
        case WIFI_SUBTYPE_ACTION:
            // Category, then the action's own fields.
            if(length < at + 1) return false;

            fixed = 0;
            break;
        default:
            return false;
    }

    mgmt->body        = frame + at + fixed;
    mgmt->body_length = length - at - fixed;
    return true;
}

/** A management frame's header, from @p mac to @p bssid, the network's: 24 bytes. */
static void mgmt_header(uint8_t *frame, unsigned subtype, const uint8_t mac[6], const uint8_t bssid[6],
                        uint16_t sequence)
{
    frame[0] = (uint8_t)(subtype << 4 | TYPE_MANAGEMENT << 2);
    frame[1] = 0;
    frame[2] = 0;
    frame[3] = 0;
    base_memcpy(frame + 4, bssid, 6);
    base_memcpy(frame + 10, mac, 6);
    base_memcpy(frame + 16, bssid, 6);
    put_le16(frame + 22, (uint16_t)(sequence << 4));
}

size_t wifi_auth_request(uint8_t *frame, size_t size, const uint8_t mac[6], const uint8_t bssid[6], uint16_t sequence)
{
    if(size < 30) return 0;

    mgmt_header(frame, WIFI_SUBTYPE_AUTH, mac, bssid, sequence);

    // Open system, transaction 1, status 0.
    put_le16(frame + 24, 0);
    put_le16(frame + 26, 1);
    put_le16(frame + 28, 0);
    return 30;
}

size_t wifi_assoc_request(uint8_t *frame, size_t size, const uint8_t mac[6], const uint8_t bssid[6], uint16_t sequence,
                          uint16_t capabilities, const uint8_t *ssid, uint8_t ssid_length, const uint8_t *rates,
                          unsigned rate_count, const uint8_t *rsn, size_t rsn_length, const uint8_t *rsnx,
                          size_t rsnx_length, const uint8_t *ht_cap, const uint8_t *vht_cap, bool wmm,
                          const uint8_t *extra, size_t extra_length)
{
    if(ssid_length > WIFI_SSID_MAX || rate_count == 0 || rsn_length > 257 || rsnx_length > 257) return 0;

    if(!extra) extra_length = 0;

    if(rate_count > WIFI_RATES_MAX) rate_count = WIFI_RATES_MAX;

    unsigned supported = rate_count < RATES_IN_SUPPORTED_RATES ? rate_count : RATES_IN_SUPPORTED_RATES;
    unsigned extended  = rate_count - supported;
    size_t   length    = 24 + 4 + 2 + ssid_length + 2 + supported + (extended ? 2 + extended : 0) + rsn_length +
                         rsnx_length + (ht_cap ? 2 + WIFI_HT_CAP : 0) + (vht_cap ? 2 + WIFI_VHT_CAP : 0) +
                         (wmm ? 2 + WIFI_WMM_INFORMATION : 0) + extra_length;

    if(length > size) return 0;

    mgmt_header(frame, WIFI_SUBTYPE_ASSOC_REQUEST, mac, bssid, sequence);
    put_le16(frame + 24, capabilities);
    put_le16(frame + 26, WIFI_LISTEN_INTERVAL);

    size_t at = 28;

    frame[at++] = ELEMENT_SSID;
    frame[at++] = ssid_length;
    base_memcpy(frame + at, ssid, ssid_length);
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

    // In Table 9-34's order: the RSN element, HT Capabilities, VHT Capabilities, the RSN Extension, 802.11ax's
    // elements, and the vendor's last.
    if(rsn_length)
    {
        base_memcpy(frame + at, rsn, rsn_length);
        at += rsn_length;
    }

    if(ht_cap)
    {
        frame[at++] = ELEMENT_HT_CAPABILITIES;
        frame[at++] = WIFI_HT_CAP;
        base_memcpy(frame + at, ht_cap, WIFI_HT_CAP);
        at += WIFI_HT_CAP;
    }

    if(vht_cap)
    {
        frame[at++] = ELEMENT_VHT_CAPABILITIES;
        frame[at++] = WIFI_VHT_CAP;
        base_memcpy(frame + at, vht_cap, WIFI_VHT_CAP);
        at += WIFI_VHT_CAP;
    }

    if(rsnx_length)
    {
        base_memcpy(frame + at, rsnx, rsnx_length);
        at += rsnx_length;
    }

    if(extra_length)
    {
        base_memcpy(frame + at, extra, extra_length);
        at += extra_length;
    }

    // WMM's Information element: version 1, and a QoS Info of 0, without U-APSD, as the station never sleeps.
    if(wmm)
    {
        frame[at++] = ELEMENT_VENDOR;
        frame[at++] = WIFI_WMM_INFORMATION;
        base_memcpy(frame + at, wfa, 3);
        frame[at + 3] = WFA_WMM;
        frame[at + 4] = WMM_INFORMATION;
        frame[at + 5] = 1;
        frame[at + 6] = 0;
        at += WIFI_WMM_INFORMATION;
    }

    return at;
}

void wifi_ht_capabilities(uint8_t out[WIFI_HT_CAP], uint16_t capabilities, uint8_t ampdu, const uint8_t mcs[16])
{
    // HT Capability Information, A-MPDU Parameters, the Supported MCS Set; no extended capabilities, transmit
    // beamforming nor antenna selection.
    base_memset(out, 0, WIFI_HT_CAP);
    put_le16(out, capabilities);
    out[2] = ampdu;
    base_memcpy(out + 3, mcs, 16);
}

void wifi_vht_capabilities(uint8_t out[WIFI_VHT_CAP], uint32_t capabilities, uint16_t rx_mcs, uint16_t rx_highest,
                           uint16_t tx_mcs, uint16_t tx_highest)
{
    put_le16(out, (uint16_t)capabilities);
    put_le16(out + 2, (uint16_t)(capabilities >> 16));
    put_le16(out + 4, rx_mcs);
    put_le16(out + 6, rx_highest);
    put_le16(out + 8, tx_mcs);
    put_le16(out + 10, tx_highest);
}

size_t wifi_addba_response(uint8_t *frame, size_t size, const uint8_t mac[6], const uint8_t bssid[6], uint16_t sequence,
                           uint8_t dialog, uint16_t status, uint16_t parameters, uint16_t timeout)
{
    if(size < 33) return 0;

    // Category, action, the dialog token, the status, and the parameters and timeout asked for.
    mgmt_header(frame, WIFI_SUBTYPE_ACTION, mac, bssid, sequence);
    frame[24] = WIFI_ACTION_BLOCK_ACK;
    frame[25] = WIFI_ADDBA_RESPONSE;
    frame[26] = dialog;
    put_le16(frame + 27, status);
    put_le16(frame + 29, parameters);
    put_le16(frame + 31, timeout);
    return 33;
}

size_t wifi_addba_request(uint8_t *frame, size_t size, const uint8_t mac[6], const uint8_t bssid[6], uint16_t sequence,
                          uint8_t dialog, uint16_t parameters, uint16_t timeout, uint16_t start)
{
    if(size < 33) return 0;

    // Category, action, the dialog token, the parameters, the timeout, and the Block Ack Starting Sequence Control:
    // fragment 0 of the first frame's sequence number.
    mgmt_header(frame, WIFI_SUBTYPE_ACTION, mac, bssid, sequence);
    frame[24] = WIFI_ACTION_BLOCK_ACK;
    frame[25] = WIFI_ADDBA_REQUEST;
    frame[26] = dialog;
    put_le16(frame + 27, parameters);
    put_le16(frame + 29, timeout);
    put_le16(frame + 31, (uint16_t)(start << 4));
    return 33;
}

size_t wifi_delba(uint8_t *frame, size_t size, const uint8_t mac[6], const uint8_t bssid[6], uint16_t sequence,
                  unsigned tid, bool initiator, uint16_t reason)
{
    if(size < 30) return 0;

    // Category, action, the DELBA Parameter Set, its initiator bit and TID, and the reason.
    mgmt_header(frame, WIFI_SUBTYPE_ACTION, mac, bssid, sequence);
    frame[24] = WIFI_ACTION_BLOCK_ACK;
    frame[25] = WIFI_DELBA;
    put_le16(frame + 26, (uint16_t)((tid & 0x0F) << 12 | (initiator ? 0x0800 : 0)));
    put_le16(frame + 28, reason);
    return 30;
}

uint16_t wifi_ba_parameters(bool amsdu, unsigned tid, unsigned buffer)
{
    // A-MSDU supported, the policy, immediate, the TID, and the buffer's frames.
    return (uint16_t)((amsdu ? 0x0001 : 0) | 0x0002 | (tid & 0x0F) << 2 | (buffer & 0x3FF) << 6);
}

bool wifi_parse_bar(const uint8_t *frame, size_t length, unsigned *tid, uint16_t *start)
{
    // A control frame of subtype 8: frame control, duration, RA, TA, BAR Control, Starting Sequence Control.
    if(length < 20 || (frame[0] & 0xFC) != 0x84) return false;

    uint16_t control = (uint16_t)(frame[16] | frame[17] << 8);

    // The compressed variant alone: not a multi-TID one, nor the basic one no HT station sends.
    if((control & 0x001E) != 0x0004) return false;

    *tid   = control >> 12;
    *start = (uint16_t)((frame[18] | frame[19] << 8) >> 4);
    return true;
}

size_t wifi_sae_commit_frame(uint8_t *frame, size_t size, const uint8_t mac[6], const uint8_t bssid[6],
                             uint16_t sequence, uint16_t status, const uint8_t *token, size_t token_length,
                             const uint8_t scalar[WIFI_SAE_SCALAR], const uint8_t element[WIFI_SAE_ELEMENT])
{
    bool   h2e    = status == WIFI_STATUS_SAE_H2E;
    size_t length = 24 + 6 + 2 + token_length + (token_length && h2e ? 3 : 0) + WIFI_SAE_SCALAR + WIFI_SAE_ELEMENT;

    if(length > size || (h2e && token_length > 254)) return 0;

    mgmt_header(frame, WIFI_SUBTYPE_AUTH, mac, bssid, sequence);
    put_le16(frame + 24, WIFI_AUTH_SAE);
    put_le16(frame + 26, 1);
    put_le16(frame + 28, status);
    put_le16(frame + 30, WIFI_SAE_GROUP);

    size_t at = 32;

    // Hunting and pecking's token follows the group; hash-to-element's is in its container, after the element.
    if(token_length && !h2e)
    {
        base_memcpy(frame + at, token, token_length);
        at += token_length;
    }

    base_memcpy(frame + at, scalar, WIFI_SAE_SCALAR);
    at += WIFI_SAE_SCALAR;
    base_memcpy(frame + at, element, WIFI_SAE_ELEMENT);
    at += WIFI_SAE_ELEMENT;

    if(token_length && h2e)
    {
        frame[at++] = ELEMENT_EXTENSION;
        frame[at++] = (uint8_t)(1 + token_length);
        frame[at++] = EXTENSION_TOKEN;
        base_memcpy(frame + at, token, token_length);
        at += token_length;
    }

    return at;
}

size_t wifi_sae_confirm_frame(uint8_t *frame, size_t size, const uint8_t mac[6], const uint8_t bssid[6],
                              uint16_t sequence, uint16_t send_confirm, const uint8_t confirm[32])
{
    if(size < 24 + 6 + 2 + 32) return 0;

    mgmt_header(frame, WIFI_SUBTYPE_AUTH, mac, bssid, sequence);
    put_le16(frame + 24, WIFI_AUTH_SAE);
    put_le16(frame + 26, 2);
    put_le16(frame + 28, 0);
    put_le16(frame + 30, send_confirm);
    base_memcpy(frame + 32, confirm, 32);
    return 64;
}

size_t wifi_sa_query(uint8_t *frame, size_t size, const uint8_t mac[6], const uint8_t bssid[6], uint16_t sequence,
                     uint8_t action, const uint8_t id[2])
{
    if(size < 28) return 0;

    mgmt_header(frame, WIFI_SUBTYPE_ACTION, mac, bssid, sequence);
    frame[24] = WIFI_ACTION_SA_QUERY;
    frame[25] = action;
    frame[26] = id[0];
    frame[27] = id[1];
    return 28;
}

size_t wifi_deauth(uint8_t *frame, size_t size, const uint8_t mac[6], const uint8_t bssid[6], uint16_t sequence,
                   uint16_t reason)
{
    if(size < 26) return 0;

    mgmt_header(frame, WIFI_SUBTYPE_DEAUTH, mac, bssid, sequence);
    put_le16(frame + 24, reason);
    return 26;
}

/** The bit of a cipher or AKM suite of 00-0F-AC; 0 for another organisation's, or a type past 31. */
static uint32_t suite_bit(const uint8_t *suite)
{
    if(suite[0] != 0x00 || suite[1] != 0x0F || suite[2] != 0xAC || suite[3] > 31) return 0;

    return 1u << suite[3];
}

bool wifi_rsn_parse(const uint8_t *element, size_t length, wifi_rsn *rsn)
{
    // The defaults of the fields left out: CCMP, CCMP, 802.1X, no capabilities, BIP-CMAC-128 (9.4.2.24.1).
    rsn->group            = WIFI_CIPHER_CCMP;
    rsn->pairwise         = WIFI_CIPHER_CCMP;
    rsn->akms             = WIFI_AKM_8021X;
    rsn->capabilities     = 0;
    rsn->group_mgmt_named = false;
    rsn->group_mgmt       = 0;

    if(length < 4 || element[0] != ELEMENT_RSN || (size_t)element[1] + 2 > length || le16(element + 2) != 1)
        return false;

    const uint8_t *e  = element + 2;
    size_t         n  = element[1];
    size_t         at = 2;

    if(at + 4 > n) return true;

    rsn->group = suite_bit(e + at);
    at += 4;

    if(at + 2 > n) return true;

    for(unsigned count = le16(e + at), i = 0; i < count; i++)
    {
        if(i == 0) rsn->pairwise = 0;

        if(at + 2 + 4 * (size_t)(i + 1) > n) return false;

        rsn->pairwise |= suite_bit(e + at + 2 + 4 * (size_t)i);
    }

    at += 2 + 4 * (size_t)le16(e + at);

    if(at + 2 > n) return true;

    for(unsigned count = le16(e + at), i = 0; i < count; i++)
    {
        if(i == 0) rsn->akms = 0;

        if(at + 2 + 4 * (size_t)(i + 1) > n) return false;

        rsn->akms |= suite_bit(e + at + 2 + 4 * (size_t)i);
    }

    at += 2 + 4 * (size_t)le16(e + at);

    if(at + 2 > n) return true;

    rsn->capabilities = le16(e + at);
    at += 2;

    // The PMKIDs, then the group management cipher.
    if(at + 2 > n) return true;

    at += 2 + 16 * (size_t)le16(e + at);

    if(at > n) return false;

    if(at + 4 <= n)
    {
        rsn->group_mgmt_named = true;
        rsn->group_mgmt       = suite_bit(e + at);
    }

    return true;
}

size_t wifi_rsn_build(uint8_t out[WIFI_RSN_STA_MAX], uint32_t akm, uint16_t capabilities, bool group_mgmt)
{
    // clang-format off
    static const uint8_t head[] = {
        ELEMENT_RSN, 0,                 // Its length, below.
        1, 0,                           // Version 1.
        0x00, 0x0F, 0xAC, 4,            // Group cipher: CCMP.
        1, 0, 0x00, 0x0F, 0xAC, 4,      // One pairwise cipher: CCMP.
        1, 0, 0x00, 0x0F, 0xAC,         // One AKM, of the type below.
    };
    // clang-format on
    size_t at = sizeof(head);

    base_memcpy(out, head, sizeof(head));
    out[at++] = akm == WIFI_AKM_SAE ? 8 : akm == WIFI_AKM_PSK_SHA256 ? 6 : 2;
    put_le16(out + at, capabilities);
    at += 2;

    if(group_mgmt)
    {
        // No PMKID; BIP-CMAC-128.
        put_le16(out + at, 0);
        out[at + 2] = 0x00;
        out[at + 3] = 0x0F;
        out[at + 4] = 0xAC;
        out[at + 5] = 6;
        at += 6;
    }

    out[1] = (uint8_t)(at - 2);
    return at;
}

size_t wifi_rsn_psk_ccmp(uint8_t out[WIFI_RSN_PSK_CCMP])
{
    uint8_t element[WIFI_RSN_STA_MAX];
    size_t  length = wifi_rsn_build(element, WIFI_AKM_PSK, 0, false);

    base_memcpy(out, element, length);
    return length;
}

/** Whether a Supported Rates value is a BSS membership selector (Table 9-80) rather than a rate. */
static bool membership_selector(uint8_t value)
{
    switch(value & 0x7F)
    {
        case 120:  // EHT PHY.
        case 121:  // GLK.
        case 122:  // HE PHY.
        case 123:  // SAE's hash-to-element only: the station's SAE then uses it.
        case 126:  // VHT PHY.
        case 127:  // HT PHY.
            return true;
        default:
            return false;
    }
}

unsigned wifi_common_rates(const uint8_t *network, unsigned network_count, const uint8_t *device, unsigned device_count,
                           unsigned phy, uint8_t out[WIFI_RATES_MAX], bool *unsupported)
{
    unsigned count = 0;

    *unsupported = false;

    for(unsigned i = 0; i < network_count; i++)
    {
        uint8_t rate  = network[i] & 0x7F;
        bool    basic = network[i] & WIFI_RATE_BASIC;
        bool    have  = false;

        if(membership_selector(network[i]))
        {
            // SAE's hash-to-element asks nothing of the rates; the station's SAE looks for it. 802.11n's needs HT,
            // 802.11ac's VHT, 802.11ax's HE.
            if(basic && rate != 123 && !(rate == 127 && phy >= WIFI_PHY_HT) && !(rate == 126 && phy >= WIFI_PHY_VHT) &&
               !(rate == 122 && phy >= WIFI_PHY_HE))
                *unsupported = true;

            continue;
        }

        for(unsigned d = 0; d < device_count && !have; d++)
            if((device[d] & 0x7F) == rate) have = true;

        if(have && count < WIFI_RATES_MAX)
            out[count++] = network[i];
        else if(!have && basic)
            *unsupported = true;
    }

    return count;
}

uint8_t wifi_data_rate(const uint8_t *rates, unsigned count)
{
    uint8_t best = 0, lowest = 0;

    for(unsigned i = 0; i < count; i++)
    {
        uint8_t rate = rates[i] & 0x7F;

        if(rate <= 48 && rate > best) best = rate;

        if(!lowest || rate < lowest) lowest = rate;
    }

    return best ? best : lowest ? lowest : 2;
}