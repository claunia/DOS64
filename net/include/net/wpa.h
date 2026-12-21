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
 * @file wpa.h
 * @brief The 802.11 layer's WPA2-Personal (D291): the passphrase's PMK, the PTK, the EAPOL-Key frames of the 4-way and
 * group key handshakes, the key data's GTK, and CCMP.
 *
 * Written from IEEE 802.11-2020: the PRF (12.7.1.2), the PSK (J.4), the pairwise key hierarchy (12.7.1.3), EAPOL-Key
 * frames (12.7.2), the 4-way handshake (12.7.6) and the group key handshake (12.7.7), CCMP (12.5.3). The primitives,
 * SHA-1's HMAC, PBKDF2, AES's key wrap and CCM, are mbedTLS's (crypto.c): the kernel's own build of it, and the host's
 * in the unit tests.
 */

#ifndef DOS64_NET_WPA_H
#define DOS64_NET_WPA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /// The primitives (crypto.c), on mbedTLS: 0, or -1 when mbedTLS failed.

    /** PBKDF2 with HMAC-SHA1 (RFC 8018): @p length bytes of key at @p out. */
    int wifi_pbkdf2_sha1(const uint8_t *password, size_t password_length, const uint8_t *salt, size_t salt_length,
                         unsigned iterations, uint8_t *out, size_t length);

    /** HMAC-SHA1 (RFC 2104) of @p length bytes: 20 bytes at @p out. */
    int wifi_hmac_sha1(const uint8_t *key, size_t key_length, const uint8_t *data, size_t length, uint8_t out[20]);

    /** AES's key unwrap (RFC 3394) with a 16-byte @p kek: @p length - 8 bytes at @p out. -1 when the check fails. */
    int wifi_aes_unwrap(const uint8_t kek[16], const uint8_t *in, size_t length, uint8_t *out);

    /** AES-128-CCM with an 8-byte MIC and a 13-byte nonce (L = 2), as CCMP takes it: encrypts @p length bytes. */
    int wifi_ccm_encrypt(const uint8_t key[16], const uint8_t nonce[13], const uint8_t *aad, size_t aad_length,
                         const uint8_t *in, size_t length, uint8_t *out, uint8_t mic[8]);

    /** Decrypts what wifi_ccm_encrypt() encrypted: -1 when the MIC is wrong, with zeros written then. */
    int wifi_ccm_decrypt(const uint8_t key[16], const uint8_t nonce[13], const uint8_t *aad, size_t aad_length,
                         const uint8_t *in, size_t length, uint8_t *out, const uint8_t mic[8]);

    /// The keys (wpa.c).

#define WIFI_PMK_LENGTH 32
#define WIFI_NONCE      32
#define WIFI_TK_LENGTH  16  ///< CCMP's temporal key.
#define WIFI_GTK_MAX    32

    /**
     * The PMK of WPA2-Personal: PBKDF2-HMAC-SHA1 of the passphrase and the SSID, 4096 iterations, 32 bytes (J.4); or a
     * passphrase of 64 hexadecimal digits taken as the PSK itself. False for a passphrase of neither form.
     */
    bool wifi_pmk(const char *passphrase, size_t length, const uint8_t *ssid, size_t ssid_length,
                  uint8_t pmk[WIFI_PMK_LENGTH]);

    /** Whether a passphrase has a form WPA2-Personal takes: 8 to 63 printable ASCII characters, or 64 hex digits. */
    bool wifi_passphrase_valid(const char *passphrase, size_t length);

    /** 802.11's PRF (12.7.1.2): @p length bytes of HMAC-SHA1(key, label || 0 || data || i) for i from 0. */
    int wifi_prf(const uint8_t *key, size_t key_length, const char *label, const uint8_t *data, size_t data_length,
                 uint8_t *out, size_t length);

    /** A PTK of CCMP: the EAPOL-Key frames' confirmation and encryption keys, and the temporal key. */
    typedef struct
    {
        uint8_t kck[16];
        uint8_t kek[16];
        uint8_t tk[WIFI_TK_LENGTH];
    } wifi_ptk;

    /**
     * Derives the PTK, PRF-384 of the PMK with "Pairwise key expansion" and the lower and higher of the addresses, then
     * of the nonces (12.7.1.3): false when the primitives failed.
     */
    bool wifi_derive_ptk(const uint8_t pmk[WIFI_PMK_LENGTH], const uint8_t aa[6], const uint8_t spa[6],
                         const uint8_t anonce[WIFI_NONCE], const uint8_t snonce[WIFI_NONCE], wifi_ptk *ptk);

    /// EAPOL-Key frames (12.7.2), from the EAPOL header on: the body of an 802.11 data frame after LLC/SNAP and 0x888E.

#define WIFI_ETHERTYPE_EAPOL 0x888E
#define WIFI_EAPOL_KEY       3   ///< EAPOL's packet type.
#define WIFI_EAPOL_KEY_RSN   2   ///< The key descriptor type of RSN.
#define WIFI_EAPOL_KEY_FIXED 99  ///< The EAPOL header (4) and the key descriptor's fields, before its key data.
#define WIFI_EAPOL_MIC_AT    81  ///< Where the Key MIC is, from the EAPOL header.

/// Key Information's bits.
#define WIFI_KEY_INFO_VERSION   0x0007  ///< The key descriptor version: 2, HMAC-SHA1-128 and AES key wrap.
#define WIFI_KEY_INFO_VERSION_2 0x0002
#define WIFI_KEY_INFO_PAIRWISE  0x0008
#define WIFI_KEY_INFO_INSTALL   0x0040
#define WIFI_KEY_INFO_ACK       0x0080
#define WIFI_KEY_INFO_MIC       0x0100
#define WIFI_KEY_INFO_SECURE    0x0200
#define WIFI_KEY_INFO_ERROR     0x0400
#define WIFI_KEY_INFO_REQUEST   0x0800
#define WIFI_KEY_INFO_ENCRYPTED 0x1000

    /** An EAPOL-Key frame read. */
    typedef struct
    {
        uint8_t        version;  ///< EAPOL's protocol version.
        uint16_t       info;     ///< Key Information: WIFI_KEY_INFO_*.
        uint16_t       key_length;
        uint64_t       replay;
        const uint8_t *nonce;  ///< 32 bytes.
        const uint8_t *rsc;    ///< 8 bytes, the group key's first packet number, least significant first.
        const uint8_t *mic;    ///< 16 bytes.
        const uint8_t *data;
        uint16_t       data_length;
    } wifi_eapol_key;

    /** Reads an EAPOL-Key frame of RSN: false for another EAPOL frame, or one too short for what it says. */
    bool wifi_eapol_key_parse(const uint8_t *eapol, size_t length, wifi_eapol_key *key);

    /**
     * Whether an EAPOL-Key frame's MIC, HMAC-SHA1-128 with @p kck over the frame with its MIC as zeros, is right. The
     * MIC is zeroed while it is reckoned, and put back.
     */
    bool wifi_eapol_key_mic_ok(const uint8_t kck[16], uint8_t *eapol, size_t length);

    /**
     * Builds an EAPOL-Key frame of RSN with EAPOL version @p version, Key Information @p info, Key Length 0, replay
     * counter @p replay, @p nonce (NULL for zeros) and @p data_length bytes of key data; with its MIC, by @p kck,
     * when @p info has WIFI_KEY_INFO_MIC. Its length, or 0 when @p size is too small.
     */
    size_t wifi_eapol_key_build(uint8_t *out, size_t size, uint8_t version, uint16_t info, uint64_t replay,
                                const uint8_t *nonce, const uint8_t *data, size_t data_length, const uint8_t kck[16]);

    /** What the key data of message 3, or of a group key message 1, gives, once unwrapped. */
    typedef struct
    {
        const uint8_t *rsn;  ///< The access point's RSN element, from its ID; NULL without one.
        size_t         rsn_length;
        uint8_t        gtk[WIFI_GTK_MAX];
        uint8_t        gtk_length;  ///< 0 without a GTK KDE.
        uint8_t        gtk_index;   ///< Its key ID.
    } wifi_key_data;

    /** Reads unwrapped key data: elements and KDEs, until the end or padding. False when they overrun it. */
    bool wifi_key_data_parse(const uint8_t *data, size_t length, wifi_key_data *out);

    /// CCMP (12.5.3): an 8-byte header after the MAC header, and an 8-byte MIC after the data.

#define WIFI_CCMP_HEADER 8
#define WIFI_CCMP_MIC    8
#define WIFI_PN_MAX      0xFFFFFFFFFFFFull

    /** Writes the CCMP header of packet number @p pn and key ID @p key_index at @p at. */
    void wifi_ccmp_header(uint8_t *at, uint64_t pn, unsigned key_index);

    /** Reads a CCMP header: false when its Ext IV bit is clear, which CCMP always sets. */
    bool wifi_ccmp_read_header(const uint8_t *at, uint64_t *pn, unsigned *key_index);

    /**
     * Encrypts the data frame at @p frame in place: its MAC header of @p header bytes, 8 bytes for the CCMP header,
     * then @p length bytes of plaintext, and room for the 8-byte MIC after them. Sets the Protected bit. Its length, or
     * 0 when the primitives failed.
     */
    size_t wifi_ccmp_encrypt(const uint8_t tk[WIFI_TK_LENGTH], uint64_t pn, unsigned key_index, uint8_t *frame,
                             size_t header, size_t length);

    /**
     * Decrypts the protected data frame at @p frame of @p length bytes, its MAC header @p header bytes, in place: the
     * plaintext, of *@p plaintext bytes, follows the CCMP header. False when the frame is too short or the MIC wrong.
     */
    bool wifi_ccmp_decrypt(const uint8_t tk[WIFI_TK_LENGTH], uint8_t *frame, size_t length, size_t header,
                           size_t *plaintext);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NET_WPA_H