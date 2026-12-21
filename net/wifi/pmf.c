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
 * @file pmf.c
 * @brief The 802.11 layer's BIP-CMAC-128, which protects group addressed management frames (D295).
 *
 * Written from IEEE 802.11-2020 12.5.4: the MMIE (9.4.2.54), the AAD built from the MAC header (12.5.4.4), and the MIC,
 * AES-128-CMAC over the AAD and the frame's body with the MMIE's MIC as zeros, its first 64 bits. Individually
 * addressed management frames are protected with CCMP (ccmp.c). Nothing here touches a device, so the host's unit tests
 * compile it.
 */

#include <base/string.h>
#include <net/wpa.h>

#define HEADER     24
#define FC1_RETRY  0x08
#define FC1_POWER  0x10
#define FC1_MORE   0x20
#define MIC_LENGTH 8
#define BODY_MAX   2312  ///< The longest body of an 802.11 frame.
#define AAD_LENGTH 20

/** The MIC of a frame whose MMIE ends it, its MIC field taken as zeros: false when the primitives failed. */
static bool bip_mic(const uint8_t igtk[WIFI_IGTK_LENGTH], const uint8_t *frame, size_t length, uint8_t mic[MIC_LENGTH])
{
    static uint8_t input[AAD_LENGTH + BODY_MAX];  // Not on the stack: the station is never entered twice at once.
    size_t         body = length - HEADER;

    if(length < HEADER + WIFI_MMIE || body > BODY_MAX) return false;

    // FC with Retry, Power Management and More Data masked; A1, A2, A3; then the body, the MIC zeroed.
    input[0] = frame[0];
    input[1] = (uint8_t)(frame[1] & ~(FC1_RETRY | FC1_POWER | FC1_MORE));
    base_memcpy(input + 2, frame + 4, 18);
    base_memcpy(input + AAD_LENGTH, frame + HEADER, body);
    base_memset(input + AAD_LENGTH + body - MIC_LENGTH, 0, MIC_LENGTH);

    uint8_t full[16];

    if(wifi_aes_cmac(igtk, input, AAD_LENGTH + body, full)) return false;

    base_memcpy(mic, full, MIC_LENGTH);
    return true;
}

size_t wifi_bip_protect(const uint8_t igtk[WIFI_IGTK_LENGTH], unsigned key_id, uint64_t ipn, uint8_t *frame,
                        size_t length)
{
    if(length < HEADER) return 0;

    uint8_t *mmie = frame + length;

    mmie[0] = WIFI_ELEMENT_MMIE;
    mmie[1] = WIFI_MMIE - 2;
    mmie[2] = (uint8_t)key_id;
    mmie[3] = (uint8_t)(key_id >> 8);

    for(int i = 0; i < 6; i++) mmie[4 + i] = (uint8_t)(ipn >> (8 * i));

    length += WIFI_MMIE;

    return bip_mic(igtk, frame, length, mmie + 10) ? length : 0;
}

bool wifi_bip_read(const uint8_t *frame, size_t length, unsigned *key_id, uint64_t *ipn)
{
    if(length < HEADER + WIFI_MMIE) return false;

    const uint8_t *mmie = frame + length - WIFI_MMIE;

    if(mmie[0] != WIFI_ELEMENT_MMIE || mmie[1] != WIFI_MMIE - 2) return false;

    *key_id = (unsigned)(mmie[2] | mmie[3] << 8);
    *ipn    = 0;

    for(int i = 5; i >= 0; i--) *ipn = *ipn << 8 | mmie[4 + i];

    return true;
}

bool wifi_bip_verify(const uint8_t igtk[WIFI_IGTK_LENGTH], const uint8_t *frame, size_t length)
{
    uint8_t mic[MIC_LENGTH], differ = 0;

    if(!bip_mic(igtk, frame, length, mic)) return false;

    const uint8_t *given = frame + length - MIC_LENGTH;

    for(int i = 0; i < MIC_LENGTH; i++) differ |= (uint8_t)(mic[i] ^ given[i]);

    return differ == 0;
}