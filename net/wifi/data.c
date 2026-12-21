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
 * @file data.c
 * @brief The 802.11 layer's data frames: their header read, and Ethernet frames turned into them and back (D291).
 *
 * Written from IEEE 802.11-2020: the data frame's format (9.3.2.1) with its address fields (Table 9-30), QoS Control
 * (9.2.4.5) and HT Control (9.2.4.6); an MSDU carries an Ethernet frame's payload after LLC/SNAP, RFC 1042's header,
 * or 802.1H's bridge tunnel for AppleTalk's AARP and Novell's IPX, as Annex P describes. A station's frames have three
 * addresses: To DS to its access point, From DS from it; a QoS station's carry QoS Control, with their TID. An A-MSDU
 * (9.3.2.2.2) carries several MSDUs, each after a subframe header of its own addresses and length, padded to 4 bytes.
 * Nothing here touches a device, so the host's unit tests compile it.
 */

#include <base/string.h>
#include <net/wifi.h>

#define TYPE_DATA         2
#define FC1_TO_DS         0x01
#define FC1_FROM_DS       0x02
#define FC1_PROTECTED     0x40
#define FC1_ORDER         0x80
#define SUBTYPE_QOS       0x08
#define SUBTYPE_NO_DATA   0x04
#define QOS_AMSDU_PRESENT 0x80
#define ETHERTYPE_AARP    0x80F3
#define ETHERTYPE_IPX     0x8137

bool wifi_parse_data(const uint8_t *frame, size_t length, wifi_data *data)
{
    base_memset(data, 0, sizeof(*data));

    if(length < WIFI_DATA_HEADER || ((frame[0] >> 2) & 0x3) != TYPE_DATA) return false;

    unsigned subtype = frame[0] >> 4;

    data->to_ds           = frame[1] & FC1_TO_DS;
    data->from_ds         = frame[1] & FC1_FROM_DS;
    data->protected_frame = frame[1] & FC1_PROTECTED;
    data->qos             = subtype & SUBTYPE_QOS;
    data->null            = subtype & SUBTYPE_NO_DATA;
    data->tid             = 16;
    data->a1              = frame + 4;
    data->a2              = frame + 10;
    data->a3              = frame + 16;
    data->header          = WIFI_DATA_HEADER;

    // A fourth address: a frame between access points, not a station's.
    if(data->to_ds && data->from_ds) return false;

    if(data->qos)
    {
        data->header += 2 + (frame[1] & FC1_ORDER ? 4 : 0);

        if(length < data->header) return false;

        data->tid   = frame[WIFI_DATA_HEADER] & 0x0F;
        data->amsdu = (frame[WIFI_DATA_HEADER] & QOS_AMSDU_PRESENT) != 0;
    }

    return true;
}

bool wifi_amsdu_next(const uint8_t *amsdu, size_t length, size_t *at, const uint8_t **da, const uint8_t **sa,
                     const uint8_t **msdu, size_t *msdu_length)
{
    // A subframe: DA, SA, the MSDU's length, big-endian, and the MSDU; the next one starts 4-byte aligned.
    if(*at >= length || length - *at < 14) return false;

    const uint8_t *sub = amsdu + *at;
    size_t         n   = (size_t)sub[12] << 8 | sub[13];

    if(n > length - *at - 14) return false;

    *da          = sub;
    *sa          = sub + 6;
    *msdu        = sub + 14;
    *msdu_length = n;
    *at += (14 + n + 3) & ~(size_t)3;
    return true;
}

size_t wifi_msdu_to_ethernet(const uint8_t *msdu, size_t length, const uint8_t da[6], const uint8_t sa[6], uint8_t *out,
                             size_t size)
{
    if(length < WIFI_LLC_SNAP || msdu[0] != 0xAA || msdu[1] != 0xAA || msdu[2] != 0x03 || msdu[3] != 0x00 ||
       msdu[4] != 0x00 || (msdu[5] != 0x00 && msdu[5] != 0xF8))
        return 0;

    size_t total = 14 + length - WIFI_LLC_SNAP;

    if(total > size || total > WIFI_ETHERNET_MAX) return 0;

    // The ethertype and payload first: @p out may be the MSDU's own buffer, 6 bytes before it.
    base_memmove(out + 12, msdu + 6, length - 6);
    base_memcpy(out, da, 6);
    base_memcpy(out + 6, sa, 6);
    return total;
}

/** The data frame of an Ethernet frame, a QoS one of TID @p tid when it is not negative: its MSDU's length, or 0. */
static size_t to_data(const uint8_t *ethernet, size_t length, const uint8_t bssid[6], const uint8_t mac[6], int tid,
                      size_t room, uint8_t *out, size_t size)
{
    if(length < 14) return 0;

    unsigned type = (unsigned)ethernet[12] << 8 | ethernet[13];

    // An ethertype gets LLC/SNAP; an 802.3 length's frame has its LLC header already.
    bool   snap   = type >= 0x0600;
    size_t msdu   = (snap ? WIFI_LLC_SNAP : 0) + length - 14;
    size_t header = tid < 0 ? WIFI_DATA_HEADER : WIFI_QOS_HEADER;

    if(header + room + msdu > size) return 0;

    out[0] = (uint8_t)(TYPE_DATA << 2 | (tid < 0 ? 0 : SUBTYPE_QOS << 4));
    out[1] = FC1_TO_DS;
    out[2] = 0;
    out[3] = 0;
    base_memcpy(out + 4, bssid, 6);
    base_memcpy(out + 10, mac, 6);
    base_memcpy(out + 16, ethernet, 6);
    out[22] = 0;
    out[23] = 0;

    // QoS Control: the TID, normal acknowledgement, a single MSDU.
    if(tid >= 0)
    {
        out[24] = (uint8_t)(tid & 0x0F);
        out[25] = 0;
    }

    uint8_t *at = out + header + room;

    if(snap)
    {
        at[0] = 0xAA;
        at[1] = 0xAA;
        at[2] = 0x03;
        at[3] = 0x00;
        at[4] = 0x00;
        at[5] = type == ETHERTYPE_AARP || type == ETHERTYPE_IPX ? 0xF8 : 0x00;
        at[6] = ethernet[12];
        at[7] = ethernet[13];
        at += WIFI_LLC_SNAP;
    }

    base_memcpy(at, ethernet + 14, length - 14);
    return msdu;
}

size_t wifi_ethernet_to_data(const uint8_t *ethernet, size_t length, const uint8_t bssid[6], const uint8_t mac[6],
                             size_t room, uint8_t *out, size_t size)
{ return to_data(ethernet, length, bssid, mac, -1, room, out, size); }

size_t wifi_ethernet_to_qos_data(const uint8_t *ethernet, size_t length, const uint8_t bssid[6], const uint8_t mac[6],
                                 uint8_t tid, size_t room, uint8_t *out, size_t size)
{ return to_data(ethernet, length, bssid, mac, tid & 0x0F, room, out, size); }