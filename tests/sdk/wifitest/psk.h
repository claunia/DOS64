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
 * @file psk.h
 * @brief WIFITEST's PSK of a passphrase, PBKDF2 of HMAC-SHA1 with the network's name, 4096 times (IEEE 802.11-2020
 * J.4.1), so that JOIN /PSK gives the 802.11 layer WPA2's key itself, which it never takes for SAE's password.
 */

#ifndef WIFITEST_PSK_H
#define WIFITEST_PSK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define WIFITEST_PSK_LENGTH 32  ///< The PSK's bytes; 64 hexadecimal digits written.

    /** The SHA-1 of @p length bytes at @p data, in @p digest. */
    void wifitest_sha1(const uint8_t *data, size_t length, uint8_t digest[20]);

    /**
     * The PSK of @p passphrase, of @p length characters, for the network named @p ssid of @p ssid_length bytes, in
     * @p psk. false when the passphrase is not of 8 to 63 characters or the name not of 1 to 32 bytes.
     */
    bool wifitest_psk(const char *passphrase, size_t length, const uint8_t *ssid, size_t ssid_length,
                      uint8_t psk[WIFITEST_PSK_LENGTH]);

    /** The PSK in @p hex, 64 hexadecimal digits in capitals and a null. */
    void wifitest_psk_hex(const uint8_t psk[WIFITEST_PSK_LENGTH], char hex[2 * WIFITEST_PSK_LENGTH + 1]);

#ifdef __cplusplus
}
#endif

#endif  // WIFITEST_PSK_H