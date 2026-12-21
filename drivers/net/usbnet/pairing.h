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
 * @file pairing.h
 * @brief The keys and certificates a host pairs with an iPhone with, made with mbedTLS.
 *
 * A pairing record holds two RSA keys of 2048 bits, the root's and the host's, and three certificates the root's key
 * signs with SHA-256: the root's own, a CA, the host's, and the device's, made from the public key the iPhone gives as
 * DevicePublicKey. Each is X.509 version 3, serial number 1, valid for ten years, named by a common name, as
 * libimobiledevice's are not, since mbedTLS reads no certificate without a name: DOS64 Root, DOS64 Host and iPhone, the
 * root's the issuer of all three. The root has basic constraints CA:TRUE, the host and the device CA:FALSE and the key
 * usages digital signature and key encipherment, and every one a subject key identifier. Keys and certificates are kept
 * in PEM. The record names the host with HostID and the computer with SystemBUID, both UUIDs in capitals. The facts are
 * from libimobiledevice, LGPL-2.1-or-later, whose code is not used.
 */

#ifndef DOS64_PAIRING_H
#define DOS64_PAIRING_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define PAIRING_PEM_MAX  2048  ///< A PEM certificate or key of 2048 bits, with room.
#define PAIRING_UUID_MAX 37

    /** The random generator mbedTLS takes: 0, or an error. */
    typedef int (*pairing_random)(void *context, unsigned char *out, size_t length);

    typedef struct
    {
        char host_id[PAIRING_UUID_MAX];
        char system_buid[PAIRING_UUID_MAX];
        char root_certificate[PAIRING_PEM_MAX];
        char root_key[PAIRING_PEM_MAX];
        char host_certificate[PAIRING_PEM_MAX];
        char host_key[PAIRING_PEM_MAX];
        char device_certificate[PAIRING_PEM_MAX];
    } pairing_record;

    /** A random UUID, version 4, in capitals: "8F0C...-...". */
    int pairing_uuid(char out[PAIRING_UUID_MAX], pairing_random random, void *context);

    /**
     * Makes the keys and certificates of @p record for the iPhone whose DevicePublicKey, an RSA public key in PEM, is
     * the
     * @p length bytes at @p device_key; valid from @p not_before to @p not_after, "YYYYMMDDhhmmss" in UTC. HostID and
     * SystemBUID are left as they are. 0, or an mbedTLS error.
     */
    int pairing_make(pairing_record *record, const uint8_t *device_key, size_t length, const char *not_before,
                     const char *not_after, pairing_random random, void *context);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_PAIRING_H