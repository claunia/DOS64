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
 * @file ccmp.c
 * @brief The 802.11 layer's CCMP, in software, for the devices that do not encrypt themselves (D291, D295).
 *
 * Written from IEEE 802.11-2020 12.5.3: the CCMP header (12.5.3.2), the additional authentication data built from the
 * MAC header (12.5.3.3.3), the nonce (12.5.3.3.4), and AES-CCM with an 8-byte MIC and 2-byte lengths. Data frames and
 * individually addressed management frames, which protected management frames protect the same way, with three
 * addresses: the station's. Nothing here touches a device, so the host's unit tests compile it.
 */

#include <base/string.h>
#include <net/wpa.h>

#define FC1_RETRY      0x08
#define FC1_POWER      0x10
#define FC1_MORE_DATA  0x20
#define FC1_PROTECTED  0x40
#define FC1_ORDER      0x80
#define FC0_QOS        0x80  ///< In a data frame's subtype: QoS data, with its QoS Control field after the header.
#define EXT_IV         0x20
#define QOS_CONTROL_AT 24
#define NONCE_MGMT     0x10  ///< The nonce flags' Management bit.

void wifi_ccmp_header(uint8_t *at, uint64_t pn, unsigned key_index)
{
    at[0] = (uint8_t)pn;
    at[1] = (uint8_t)(pn >> 8);
    at[2] = 0;
    at[3] = (uint8_t)(EXT_IV | (key_index & 3) << 6);
    at[4] = (uint8_t)(pn >> 16);
    at[5] = (uint8_t)(pn >> 24);
    at[6] = (uint8_t)(pn >> 32);
    at[7] = (uint8_t)(pn >> 40);
}

bool wifi_ccmp_read_header(const uint8_t *at, uint64_t *pn, unsigned *key_index)
{
    if(!(at[3] & EXT_IV)) return false;

    *pn        = (uint64_t)at[0] | (uint64_t)at[1] << 8 | (uint64_t)at[4] << 16 | (uint64_t)at[5] << 24 |
                 (uint64_t)at[6] << 32 | (uint64_t)at[7] << 40;
    *key_index = at[3] >> 6;
    return true;
}

/**
 * The AAD and nonce of a frame's MAC header of @p header bytes, 24 or more, and its packet number: the AAD's length,
 * the frame control field with a data frame's subtype bits, Retry, Power Management and More Data masked, Protected set
 * and Order masked in a QoS frame, the three addresses, the sequence control with its sequence number masked, and the
 * QoS Control's TID; a management frame's nonce has its Management flag set.
 */
static size_t aad_nonce(const uint8_t *frame, size_t header, uint64_t pn, uint8_t aad[32], uint8_t nonce[13])
{
    bool    management = ((frame[0] >> 2) & 3) == 0;
    bool    qos        = !management && (frame[0] & FC0_QOS) && header >= QOS_CONTROL_AT + 2;
    uint8_t priority   = qos ? frame[QOS_CONTROL_AT] & 0x0F : 0;
    size_t  length     = 22;

    aad[0] = management ? frame[0] : frame[0] & 0x8F;
    aad[1] = (uint8_t)((frame[1] & ~(FC1_RETRY | FC1_POWER | FC1_MORE_DATA | (qos ? FC1_ORDER : 0))) | FC1_PROTECTED);
    base_memcpy(aad + 2, frame + 4, 18);
    aad[20] = frame[22] & 0x0F;
    aad[21] = 0;

    if(qos)
    {
        aad[22] = priority;
        aad[23] = 0;
        length  = 24;
    }

    nonce[0] = management ? NONCE_MGMT : priority;
    base_memcpy(nonce + 1, frame + 10, 6);

    for(int i = 0; i < 6; i++) nonce[7 + i] = (uint8_t)(pn >> (40 - 8 * i));

    return length;
}

size_t wifi_ccmp_encrypt(const uint8_t tk[WIFI_TK_LENGTH], uint64_t pn, unsigned key_index, uint8_t *frame,
                         size_t header, size_t length)
{
    uint8_t  aad[32], nonce[13];
    uint8_t *data = frame + header + WIFI_CCMP_HEADER;

    frame[1] |= FC1_PROTECTED;
    wifi_ccmp_header(frame + header, pn, key_index);

    size_t aad_length = aad_nonce(frame, header, pn, aad, nonce);

    if(wifi_ccm_encrypt(tk, nonce, aad, aad_length, data, length, data, data + length)) return 0;

    return header + WIFI_CCMP_HEADER + length + WIFI_CCMP_MIC;
}

bool wifi_ccmp_decrypt(const uint8_t tk[WIFI_TK_LENGTH], uint8_t *frame, size_t length, size_t header,
                       size_t *plaintext)
{
    uint64_t pn;
    unsigned key_index;

    if(length < header + WIFI_CCMP_HEADER + WIFI_CCMP_MIC || !wifi_ccmp_read_header(frame + header, &pn, &key_index))
        return false;

    uint8_t  aad[32], nonce[13];
    size_t   aad_length = aad_nonce(frame, header, pn, aad, nonce);
    size_t   n          = length - header - WIFI_CCMP_HEADER - WIFI_CCMP_MIC;
    uint8_t *data       = frame + header + WIFI_CCMP_HEADER;

    if(wifi_ccm_decrypt(tk, nonce, aad, aad_length, data, n, data, data + n)) return false;

    *plaintext = n;
    return true;
}