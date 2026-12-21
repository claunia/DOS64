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
 * @file wpa.c
 * @brief The 802.11 layer's WPA2-Personal keys and EAPOL-Key frames (D291).
 *
 * Written from IEEE 802.11-2020: the PRF (12.7.1.2), the PSK of a passphrase (J.4), the PTK of CCMP (12.7.1.3, Table
 * 12-8), the EAPOL-Key frame (12.7.2, Figure 12-32) with key descriptor version 2's HMAC-SHA1-128 MIC, and the KDEs of
 * the key data (12.7.2, Table 12-9). Nothing here touches a device, so the host's unit tests compile it.
 */

#include <base/string.h>
#include <net/wpa.h>

#define ELEMENT_RSN    48
#define ELEMENT_VENDOR 221
#define KDE_GTK        1  ///< The GTK KDE's data type, after the OUI 00-0F-AC.
#define PSK_ITERATIONS 4096

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

static void put_be16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static int hex_digit(char c)
{
    if(c >= '0' && c <= '9') return c - '0';
    if(c >= 'a' && c <= 'f') return c - 'a' + 10;
    if(c >= 'A' && c <= 'F') return c - 'A' + 10;

    return -1;
}

bool wifi_passphrase_valid(const char *passphrase, size_t length)
{
    if(length == 64)
    {
        for(size_t i = 0; i < 64; i++)
            if(hex_digit(passphrase[i]) < 0) return false;

        return true;
    }

    if(length < 8 || length > 63) return false;

    for(size_t i = 0; i < length; i++)
        if(passphrase[i] < 0x20 || passphrase[i] > 0x7E) return false;

    return true;
}

bool wifi_pmk(const char *passphrase, size_t length, const uint8_t *ssid, size_t ssid_length,
              uint8_t pmk[WIFI_PMK_LENGTH])
{
    if(!wifi_passphrase_valid(passphrase, length)) return false;

    if(length == 64)
    {
        for(size_t i = 0; i < WIFI_PMK_LENGTH; i++)
            pmk[i] = (uint8_t)(hex_digit(passphrase[2 * i]) << 4 | hex_digit(passphrase[2 * i + 1]));

        return true;
    }

    return !wifi_pbkdf2_sha1((const uint8_t *)passphrase, length, ssid, ssid_length, PSK_ITERATIONS, pmk,
                             WIFI_PMK_LENGTH);
}

int wifi_prf(const uint8_t *key, size_t key_length, const char *label, const uint8_t *data, size_t data_length,
             uint8_t *out, size_t length)
{
    uint8_t input[128];
    size_t  label_length = base_strlen(label);
    size_t  at           = label_length + 1 + data_length;

    if(at + 1 > sizeof(input)) return -1;

    base_memcpy(input, label, label_length);
    input[label_length] = 0;
    base_memcpy(input + label_length + 1, data, data_length);

    for(uint8_t i = 0; length > 0; i++)
    {
        uint8_t digest[20];

        input[at] = i;

        if(wifi_hmac_sha1(key, key_length, input, at + 1, digest)) return -1;

        size_t n = length < sizeof(digest) ? length : sizeof(digest);

        base_memcpy(out, digest, n);
        out += n;
        length -= n;
    }

    base_memset(input, 0, sizeof(input));
    return 0;
}

bool wifi_derive_ptk(const uint8_t pmk[WIFI_PMK_LENGTH], const uint8_t aa[6], const uint8_t spa[6],
                     const uint8_t anonce[WIFI_NONCE], const uint8_t snonce[WIFI_NONCE], wifi_ptk *ptk)
{
    uint8_t data[6 + 6 + WIFI_NONCE + WIFI_NONCE], out[48];
    bool    aa_first     = base_memcmp(aa, spa, 6) < 0;
    bool    anonce_first = base_memcmp(anonce, snonce, WIFI_NONCE) < 0;

    base_memcpy(data, aa_first ? aa : spa, 6);
    base_memcpy(data + 6, aa_first ? spa : aa, 6);
    base_memcpy(data + 12, anonce_first ? anonce : snonce, WIFI_NONCE);
    base_memcpy(data + 12 + WIFI_NONCE, anonce_first ? snonce : anonce, WIFI_NONCE);

    bool ok = !wifi_prf(pmk, WIFI_PMK_LENGTH, "Pairwise key expansion", data, sizeof(data), out, sizeof(out));

    if(ok)
    {
        base_memcpy(ptk->kck, out, 16);
        base_memcpy(ptk->kek, out + 16, 16);
        base_memcpy(ptk->tk, out + 32, 16);
    }

    base_memset(out, 0, sizeof(out));
    return ok;
}

bool wifi_eapol_key_parse(const uint8_t *eapol, size_t length, wifi_eapol_key *key)
{
    base_memset(key, 0, sizeof(*key));

    // EAPOL's header: version, type, body length; then the key descriptor's type.
    if(length < WIFI_EAPOL_KEY_FIXED || eapol[1] != WIFI_EAPOL_KEY || eapol[4] != WIFI_EAPOL_KEY_RSN) return false;

    size_t body = be16(eapol + 2);

    if(body + 4 > length || body + 4 < WIFI_EAPOL_KEY_FIXED) return false;

    key->version    = eapol[0];
    key->info       = be16(eapol + 5);
    key->key_length = be16(eapol + 7);

    for(int i = 0; i < 8; i++) key->replay = key->replay << 8 | eapol[9 + i];

    key->nonce       = eapol + 17;
    key->rsc         = eapol + 65;
    key->mic         = eapol + WIFI_EAPOL_MIC_AT;
    key->data_length = be16(eapol + 97);
    key->data        = eapol + WIFI_EAPOL_KEY_FIXED;

    return WIFI_EAPOL_KEY_FIXED + (size_t)key->data_length <= body + 4;
}

/** The MIC of an EAPOL-Key frame whose MIC field is zeros: HMAC-SHA1's first 16 bytes over it. False on failure. */
static bool compute_mic(const uint8_t kck[16], const uint8_t *eapol, size_t length, uint8_t mic[16])
{
    uint8_t digest[20];

    if(length < WIFI_EAPOL_KEY_FIXED || wifi_hmac_sha1(kck, 16, eapol, length, digest)) return false;

    base_memcpy(mic, digest, 16);
    return true;
}

bool wifi_eapol_key_mic_ok(const uint8_t kck[16], uint8_t *eapol, size_t length)
{
    uint8_t mic[16], given[16];

    if(length < WIFI_EAPOL_KEY_FIXED) return false;

    base_memcpy(given, eapol + WIFI_EAPOL_MIC_AT, 16);
    base_memset(eapol + WIFI_EAPOL_MIC_AT, 0, 16);

    bool computed = compute_mic(kck, eapol, length, mic);

    base_memcpy(eapol + WIFI_EAPOL_MIC_AT, given, 16);

    if(!computed) return false;

    // In constant time, as a MIC is checked.
    uint8_t differ = 0;

    for(int i = 0; i < 16; i++) differ |= (uint8_t)(mic[i] ^ given[i]);

    return differ == 0;
}

size_t wifi_eapol_key_build(uint8_t *out, size_t size, uint8_t version, uint16_t info, uint64_t replay,
                            const uint8_t *nonce, const uint8_t *data, size_t data_length, const uint8_t kck[16])
{
    size_t length = WIFI_EAPOL_KEY_FIXED + data_length;

    if(length > size || data_length > 0xFFFF - (WIFI_EAPOL_KEY_FIXED - 4)) return 0;

    base_memset(out, 0, WIFI_EAPOL_KEY_FIXED);
    out[0] = version;
    out[1] = WIFI_EAPOL_KEY;
    put_be16(out + 2, (uint16_t)(length - 4));
    out[4] = WIFI_EAPOL_KEY_RSN;
    put_be16(out + 5, info);

    // Key Length: 0 in the station's messages of RSN.
    for(int i = 0; i < 8; i++) out[9 + i] = (uint8_t)(replay >> (56 - 8 * i));

    if(nonce) base_memcpy(out + 17, nonce, WIFI_NONCE);

    put_be16(out + 97, (uint16_t)data_length);

    if(data_length) base_memcpy(out + WIFI_EAPOL_KEY_FIXED, data, data_length);

    if(info & WIFI_KEY_INFO_MIC && !compute_mic(kck, out, length, out + WIFI_EAPOL_MIC_AT)) return 0;

    return length;
}

bool wifi_key_data_parse(const uint8_t *data, size_t length, wifi_key_data *out)
{
    base_memset(out, 0, sizeof(*out));

    for(size_t at = 0; at < length;)
    {
        uint8_t id = data[at];

        // Padding: 0xDD and zeros to the end.
        if(id == ELEMENT_VENDOR && (at + 1 >= length || data[at + 1] == 0)) break;

        if(at + 2 > length) return false;

        uint8_t        n = data[at + 1];
        const uint8_t *e = data + at + 2;

        if(at + 2 + n > length) return false;

        if(id == ELEMENT_RSN && !out->rsn)
        {
            out->rsn        = data + at;
            out->rsn_length = 2 + (size_t)n;
        }
        else if(id == ELEMENT_VENDOR && n >= 6 && e[0] == 0x00 && e[1] == 0x0F && e[2] == 0xAC && e[3] == KDE_GTK)
        {
            // The GTK KDE: its key ID and Tx bit, a reserved byte, then the GTK.
            size_t gtk = (size_t)n - 6;

            if(gtk > WIFI_GTK_MAX || gtk == 0) return false;

            out->gtk_index  = e[4] & 0x03;
            out->gtk_length = (uint8_t)gtk;
            base_memcpy(out->gtk, e + 6, gtk);
        }

        at += 2 + (size_t)n;
    }

    return true;
}