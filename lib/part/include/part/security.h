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
 * @file security.h
 * @brief DR-DOS 6's system security on disk, as its SETUP writes it (D241).
 *
 * A secured partition has its MBR type plus 0xC0 (0xC1, 0xC4, 0xC5, 0xC6, and since DR-DOS 7 0xCB, 0xCC, 0xCE and
 * 0xCF for FAT32 and the LBA types), or plus 0xD0 as Multiuser DOS secures them, so that other systems leave it alone;
 * a secured extended partition still holds logical ones. A GPT basic data partition is secured by giving it DOS64's
 * own type GUID, part_guid_secured_data, and a GPT disk keeps its Master Key in its protective MBR, at the same place.
 * The Master Key's hash is in the MBR, at offset 0x1BA, with the hash minus PART_SECURITY_CHECK at 0x1B6, where a disk
 * signature would otherwise be. The User Keys' hashes are in USER.SYS, in the security directory: "US0" and CR LF, then
 * six bytes for each user, its number and its key's hash, little endian. A key is 1 to 12 letters, digits, apostrophes,
 * underscores or hyphens, in either case.
 */

#ifndef DOS64_PART_SECURITY_H
#define DOS64_PART_SECURITY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define PART_SECURITY_KEY_CHARS 12           ///< Characters of a key, at most.
#define PART_SECURITY_MBR       0x1B6        ///< The 8 bytes of the MBR the Master Key's hash is in.
#define PART_SECURITY_CHECK     0xAA55AA56u  ///< What the hash at 0x1BA is more than the value at 0x1B6.
#define PART_SECURITY_USERS     "USER.SYS"

    /** A user of USER.SYS: its number, 0 for the User Key DR DOS 6's SETUP sets, and its key's hash. */
    typedef struct
    {
        uint16_t user;
        uint32_t hash;
    } part_security_user;

    /** DOS64's GPT type of a secured basic data partition, 615E9BE6-E39E-4349-B393-357939F8AB2A, as stored on disk. */
    extern const uint8_t part_guid_secured_data[16];

    /** Whether @p key may be a key: 1 to 12 of A-Z, a-z, 0-9, ', _ and -. */
    bool part_security_valid_key(const char *key);

    /**
     * The hash of a key, in either case, for user @p user (0 for the Master Key and the User Key DR DOS 6 sets);
     * 0 for an empty key.
     */
    uint32_t part_security_hash(const char *key, uint16_t user);

    /** Whether an MBR type is a secured partition's. */
    bool part_type_secured(uint8_t type);

    /** The type a secured partition has without its security; other types as they are. */
    uint8_t part_type_unsecured(uint8_t type);

    /** The type of a partition of @p type once secured, as DR-DOS secures them; 0 for types it does not. */
    uint8_t part_type_secure(uint8_t type);

    /** The Master Key's hash an MBR holds, when it holds one with its check; false otherwise. */
    bool part_security_master(const uint8_t mbr[512], uint32_t *hash);

    /** Writes the Master Key's hash, with its check, into an MBR; 0 clears both. */
    void part_security_set_master(uint8_t mbr[512], uint32_t hash);

    /** The users USER.SYS holds, at most @p max in @p out; how many it has, 0 when it is not one. */
    size_t part_security_read_users(const uint8_t *data, size_t length, part_security_user *out, size_t max);

    /** Writes USER.SYS for @p count users to @p out (@p size bytes); its length, or 0 when it does not fit. */
    size_t part_security_write_users(const part_security_user *users, size_t count, uint8_t *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_PART_SECURITY_H