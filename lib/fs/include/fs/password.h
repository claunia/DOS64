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
 * @file password.h
 * @brief DR-DOS's file and directory passwords on FAT12 and FAT16, as DR DOS 6 writes them (D238).
 *
 * A protected file or directory has the hidden attribute set, a 16-bit hash of its password where the creation time
 * would be (offset 0x0E), and the protection level in the word at offset 0x14: what world, group and owner need the
 * password for. A single-user system sets the same rights for all three: PASSWORD /R (or /P on a directory) needs
 * it to read, write and delete, /W to write and delete, /D to delete, rename or change the attributes.
 */

#ifndef DOS64_FS_PASSWORD_H
#define DOS64_FS_PASSWORD_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define FS_DRDOS_PASSWORD_LENGTH 8  ///< Characters of a password that count.

/// The word at offset 0x14: bits 0-3 the owner's, 4-7 the group's, 8-11 the world's.
#define FS_DRDOS_NEEDS_DELETE 0x0111  ///< Deleting, renaming or changing the attributes needs the password.
#define FS_DRDOS_NEEDS_WRITE  0x0444  ///< Writing needs it.
#define FS_DRDOS_NEEDS_READ   0x0888  ///< Reading or copying needs it.

/// The levels PASSWORD sets.
#define FS_DRDOS_LEVEL_DELETE 0x0111  ///< /D.
#define FS_DRDOS_LEVEL_WRITE  0x0555  ///< /W: write and delete.
#define FS_DRDOS_LEVEL_READ   0x0DDD  ///< /R, and /P on directories: read, write and delete.

    /**
     * The 8-byte field a password is hashed from: its first eight characters, letters of ASCII in capitals, and
     * blanks after it. A password in another script is upper-cased in the code page before. False for a password
     * with nothing but blanks, which is no password.
     */
    bool fs_drdos_password_field(const char *password, uint8_t field[FS_DRDOS_PASSWORD_LENGTH]);

    /**
     * The hash DR-DOS keeps of a password field, 0 for a blank one, which is no password, and never 0 for another:
     * the field's bytes summed, each
     * byte, taken from the last to the first, XORed with the sum, and the four words they make, as little-endian
     * pairs, rotated left by 4, 3, 2 and 1 bits and XORed together.
     */
    uint16_t fs_drdos_password_hash(const uint8_t field[FS_DRDOS_PASSWORD_LENGTH]);

    /** Whether the rights word at offset 0x14 makes anyone need the password for what @p needs names. */
    static inline bool fs_drdos_needs(uint16_t rights, uint16_t needs) { return (rights & needs) != 0; }

#ifdef __cplusplus
}
#endif

#endif  // DOS64_FS_PASSWORD_H