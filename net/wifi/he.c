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
 * @file he.c
 * @brief The 802.11 layer's 802.11ax (D306): the HE Capabilities, HE Operation and HE 6 GHz Band Capabilities
 * elements, HE's rates, and what tells of 6 GHz's access points, the Reduced Neighbor Report element and FILS Discovery
 * frames.
 *
 * Written from IEEE 802.11ax-2021: the HE Capabilities element (9.4.2.248), whose Supported HE-MCS And NSS Set has the
 * maps of 160 and 80+80 MHz only when the PHY capabilities' Channel Width Set has them; the HE Operation element
 * (9.4.2.249) and its 6 GHz Operation Information; the HE 6 GHz Band Capabilities element (9.4.2.263); the Reduced
 * Neighbor Report element (9.4.2.170) with its TBTT Information fields of each length; HE's rates (27.5, Tables 27-55
 * to 27-62); and IEEE 802.11-2020's FILS Discovery frame (9.6.7.36) and the CRC-32 of the frame check sequence
 * (9.2.4.8), of which the Short SSID is made.
 */

#include <base/string.h>
#include <net/wifi.h>

#define ELEMENT_EXTENSION 255
#define EXTENSION_HE_CAP  35  ///< The Element ID Extensions: HE Capabilities,
#define EXTENSION_HE_6GHZ 59  ///< HE 6 GHz Band Capabilities.

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t le32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static void put_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

/** The HE-MCS maps an HE Capabilities element has, by its PHY capabilities' Channel Width Set: 2, 4 or 6. */
static unsigned mcs_maps(const uint8_t phy[11])
{ return 2 + (phy[0] & WIFI_HE_PHY0_160MHZ ? 2 : 0) + (phy[0] & WIFI_HE_PHY0_80P80MHZ ? 2 : 0); }

bool wifi_he_parse(const uint8_t *body, size_t length, wifi_he *he)
{
    base_memset(he, 0, sizeof(*he));

    if(length < 6 + 11 + 4) return false;

    base_memcpy(he->mac, body, 6);
    base_memcpy(he->phy, body + 6, 11);

    unsigned maps = mcs_maps(he->phy);

    if(length < 6 + 11 + 2 * (size_t)maps) return false;

    for(unsigned i = 0; i < maps; i++) he->mcs[i] = le16(body + 17 + 2 * i);

    // A map not given is of no stream.
    for(unsigned i = maps; i < 6; i++) he->mcs[i] = 0xFFFF;

    return true;
}

size_t wifi_he_element(uint8_t *out, size_t size, const wifi_he *he)
{
    unsigned maps   = mcs_maps(he->phy);
    size_t   length = 2 + 1 + 6 + 11 + 2 * (size_t)maps;

    if(size < length) return 0;

    out[0] = ELEMENT_EXTENSION;
    out[1] = (uint8_t)(length - 2);
    out[2] = EXTENSION_HE_CAP;
    base_memcpy(out + 3, he->mac, 6);
    base_memcpy(out + 9, he->phy, 11);
    out[9 + 6] &= (uint8_t)~WIFI_HE_PHY6_PPE;  // No PPE thresholds follow.

    for(unsigned i = 0; i < maps; i++) put_le16(out + 20 + 2 * i, he->mcs[i]);

    return length;
}

size_t wifi_he_6ghz_element(uint8_t *out, size_t size, uint16_t info)
{
    if(size < 5) return 0;

    out[0] = ELEMENT_EXTENSION;
    out[1] = 3;
    out[2] = EXTENSION_HE_6GHZ;
    put_le16(out + 3, info);
    return 5;
}

int wifi_he_max_mcs(uint16_t map, unsigned nss)
{
    if(nss < 1 || nss > 8) return -1;

    switch(map >> 2 * (nss - 1) & 3)
    {
        case 0:
            return 7;
        case 1:
            return 9;
        case 2:
            return 11;
        default:
            return -1;
    }
}

bool wifi_he_op_parse(const uint8_t *body, size_t length, wifi_he_op *op)
{
    base_memset(op, 0, sizeof(*op));

    // HE Operation Parameters (3), BSS Color Information (1), Basic HE-MCS And NSS Set (2).
    if(length < 6) return false;

    op->parameters = (uint32_t)body[0] | (uint32_t)body[1] << 8 | (uint32_t)body[2] << 16;
    op->bss_color  = body[3];
    op->basic_mcs  = le16(body + 4);

    size_t at = 6;

    // VHT Operation Information (3), Max Co-Hosted BSSID Indicator (1), then 6 GHz Operation Information (5).
    if(op->parameters & WIFI_HE_OP_VHT_INFO) at += 3;
    if(op->parameters & WIFI_HE_OP_COHOSTED) at += 1;

    if(at > length) return false;

    if(op->parameters & WIFI_HE_OP_6GHZ)
    {
        if(at + 5 > length) return false;

        static const uint8_t widths[4] = {20, 40, 80, 160};

        op->six      = true;
        op->primary  = body[at];
        op->width    = widths[body[at + 1] & 3];
        op->ccfs0    = body[at + 2];
        op->ccfs1    = body[at + 3];
        op->min_rate = body[at + 4];

        // Width 3 is 160 MHz when the second segment is 160's centre, 8 channels from the first's; else 80+80 MHz,
        // which the layer takes as the primary 80 MHz.
        if(op->width == 160 && (op->ccfs1 == 0 || (op->ccfs1 != op->ccfs0 + 8 && op->ccfs0 != op->ccfs1 + 8)))
            op->width = 80;
    }

    return true;
}

uint32_t wifi_he_kbps(unsigned mcs, unsigned nss, unsigned width, unsigned gi)
{
    // Data subcarriers by width; coded bits a subcarrier carries, in twelfths, by MCS; symbol length in 0.1 us by GI.
    static const uint16_t subcarriers[] = {234, 468, 980, 1960};
    static const uint8_t  twelfths[12]  = {6, 12, 18, 24, 36, 48, 54, 60, 72, 80, 90, 100};
    static const uint8_t  symbol[3]     = {136, 144, 160};

    unsigned w = width == 20 ? 0 : width == 40 ? 1 : width == 80 ? 2 : width == 160 ? 3 : 4;

    if(mcs > 11 || nss < 1 || nss > 8 || w > 3 || gi > 2) return 0;

    uint64_t bits = (uint64_t)subcarriers[w] * twelfths[mcs] * nss * 10000;
    uint64_t per  = 12u * symbol[gi];

    return (uint32_t)((bits + per / 2) / per);
}

uint32_t wifi_short_ssid(const uint8_t *ssid, size_t length)
{
    uint32_t crc = 0xFFFFFFFF;

    for(size_t i = 0; i < length; i++)
    {
        crc ^= ssid[i];

        for(int b = 0; b < 8; b++) crc = crc & 1 ? crc >> 1 ^ 0xEDB88320 : crc >> 1;
    }

    return ~crc;
}

unsigned wifi_rnr_parse(const uint8_t *body, size_t length, wifi_neighbor *out, unsigned max)
{
    unsigned n = 0;

    // Neighbor AP Information fields: TBTT Information Header (2), Operating Class, Channel Number, then its TBTT
    // Information fields.
    for(size_t at = 0; at + 4 <= length;)
    {
        uint16_t header = le16(body + at);
        unsigned type = header & 3, count = (header >> 4 & 0x0F) + 1, size = header >> 8;
        uint8_t  op_class = body[at + 2], channel = body[at + 3];

        at += 4;

        for(unsigned k = 0; k < count; k++, at += size)
        {
            if(at + size > length) return n;

            // Type 0 alone is defined; each field starts with the Neighbor AP TBTT Offset.
            if(type != 0 || size < 1 || n == max) continue;

            const uint8_t *f = body + at;
            wifi_neighbor *a = &out[n];

            base_memset(a, 0, sizeof(*a));
            a->op_class = op_class;
            a->channel  = channel;
            a->mhz      = (uint16_t)wifi_mhz(wifi_class_band(op_class), channel);

            // By its length: BSSID (6), Short SSID (4), BSS Parameters (1), 20 MHz PSD (1), MLD Parameters (3).
            switch(size)
            {
                case 2:
                    a->params_valid = true;
                    a->params       = f[1];
                    break;
                case 5:
                case 6:
                    a->short_ssid_valid = true;
                    a->short_ssid       = le32(f + 1);

                    if(size == 6)
                    {
                        a->params_valid = true;
                        a->params       = f[5];
                    }
                    break;
                case 7:
                case 8:
                case 9:
                case 10:
                    a->bssid_valid = true;
                    base_memcpy(a->bssid, f + 1, 6);

                    if(size >= 8)
                    {
                        a->params_valid = true;
                        a->params       = f[7];
                    }
                    break;
                default:
                    if(size < 11) break;

                    a->bssid_valid = true;
                    base_memcpy(a->bssid, f + 1, 6);
                    a->short_ssid_valid = true;
                    a->short_ssid       = le32(f + 7);

                    if(size >= 12)
                    {
                        a->params_valid = true;
                        a->params       = f[11];
                    }
                    break;
            }

            n++;
        }
    }

    return n;
}

bool wifi_parse_fils_discovery(const uint8_t *frame, size_t length, wifi_fils *fils)
{
    base_memset(fils, 0, sizeof(*fils));

    // A management action frame: Public (4), FILS Discovery (34), the FILS Discovery Frame Control, Timestamp (8),
    // Beacon Interval (2), then the SSID or the Short SSID.
    if(length < 24 + 2 + 2 + 8 + 2 || ((frame[0] >> 2) & 3) != 0 || (frame[0] >> 4) != WIFI_SUBTYPE_ACTION ||
       frame[24] != 4 || frame[25] != 34)
        return false;

    uint16_t control = le16(frame + 26);
    size_t   at      = 38;

    fils->bssid    = frame + 16;
    fils->interval = le16(frame + 36);

    if(control & 0x0040)
    {
        if(at + 4 > length) return false;

        fils->short_ssid = le32(frame + at);
        return true;
    }

    size_t n = (control & 0x1F) + 1u;

    if(at + n > length) return false;

    fils->ssid        = frame + at;
    fils->ssid_length = (uint8_t)n;
    fils->short_ssid  = wifi_short_ssid(fils->ssid, n);
    return true;
}