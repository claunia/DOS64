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
 * @brief Passwords of files and directories: DR-DOS's on FAT12 and FAT16 (D238), DOS64's on the others (D239).
 *
 * A protected file or directory has the hidden attribute set, a 16-bit hash of its password where the creation time
 * would be (offset 0x0E), and the protection level in the word at offset 0x14: what world, group and owner need the
 * password for. A single-user system sets the same rights for all three: PASSWORD /R (or /P on a directory) needs
 * it to read, write and delete, /W to write and delete, /D to delete, rename or change the attributes.
 *
 * Volumes without those fields, FAT32 and exFAT, keep the same rights and salted hashes of the same password field in
 * a hidden file of each directory, FS_PASSWORD_FILE (D239).
 */

#ifndef DOS64_FS_PASSWORD_H
#define DOS64_FS_PASSWORD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <fs/fs.h>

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

#define FS_PASSWORD_FILE       "DOS64.PWD"  ///< The hidden file of each directory on volumes without DR-DOS's fields.
#define FS_PASSWORD_SALT       16
#define FS_PASSWORD_HASH       32
#define FS_PASSWORD_ITERATIONS 4096  ///< PBKDF2's rounds.

    /** The password of a file or directory, as its volume keeps it (D239). */
    typedef struct
    {
        uint16_t rights;  ///< DR-DOS's rights word (FS_DRDOS_LEVEL_*); 0 when there is no password.
        bool     drdos;   ///< Kept in the entry as DR-DOS does, with @c drdos_hash; otherwise salted.
        uint16_t drdos_hash;
        uint8_t  salt[FS_PASSWORD_SALT];
        uint8_t  hash[FS_PASSWORD_HASH];  ///< PBKDF2-HMAC-SHA256 of the password field under the salt.
    } fs_password;

    /** Whether a volume keeps passwords as DR-DOS does, in the entries, rather than in FS_PASSWORD_FILE. */
    bool fs_password_drdos_volume(fs_volume *volume);

    /** Whether @p name is FS_PASSWORD_FILE's, which no program reaches. */
    bool fs_password_is_file(const char *name);

    /** The password of @p entry, found in @p directory; rights 0 when it has none. */
    fs_status fs_password_get(fs_volume *volume, const fs_entry *directory, const fs_entry *entry, fs_password *out);

    /** Whether @p password, as it was typed, is the one @p kept has. */
    bool fs_password_matches(const fs_password *kept, const char *password);

    /**
     * Gives @p entry, in @p directory, @p password with @p rights, or removes its password with rights 0. The salt,
     * random, is only used on volumes that keep salted hashes. FS_NAME_INVALID for a blank password, and for the root
     * and FS_PASSWORD_FILE, which have none.
     */
    fs_status fs_password_set(fs_volume *volume, const fs_entry *directory, const fs_entry *entry, uint16_t rights,
                              const char *password, const uint8_t salt[FS_PASSWORD_SALT]);

    /**
     * Gives @p entry's password, in @p directory, the level @p rights, keeping the password. FS_NOT_FOUND when it has
     * none.
     */
    fs_status fs_password_set_level(fs_volume *volume, const fs_entry *directory, const fs_entry *entry,
                                    uint16_t rights);

    /** Forgets the password of @p name, which was deleted from @p directory. */
    fs_status fs_password_forget(fs_volume *volume, const fs_entry *directory, const char *name);

    /**
     * Moves the password of @p name in @p from to @p new_name in @p to, as the entry was renamed or moved; the same
     * directory renames it. On volumes with DR-DOS's fields the entry took it along.
     */
    fs_status fs_password_move(fs_volume *volume, const fs_entry *from, const char *name, const fs_entry *to,
                               const char *new_name);

    /**
     * The password of @p name in the bytes of a FS_PASSWORD_FILE, @p size of them, as fs_password_get() reads it:
     * rights 0 when it has none, and for an empty file. FS_CORRUPT for bytes that are no password file.
     */
    fs_status fs_password_file_find(const uint8_t *data, size_t size, const char *name, fs_password *out);

    /**
     * The bytes of a FS_PASSWORD_FILE, @p data and @p size, made anew in memory @p allocate gives, @p out and
     * @p out_size: without the record of @p name, when it is not NULL, and with @p record's for @p new_name, when it is
     * not NULL. An @p out_size of 0, and @p out NULL, when no record is left and the file goes.
     */
    fs_status fs_password_file_edit(const uint8_t *data, size_t size, const char *name, const char *new_name,
                                    const fs_password *record, void *(*allocate)(size_t), void (*release)(void *),
                                    uint8_t **out, size_t *out_size);

    /**
     * Makes the salted record of @p password with @p rights, as volumes without DR-DOS's fields keep it.
     * FS_NAME_INVALID for a blank password.
     */
    fs_status fs_password_make(uint16_t rights, const char *password, const uint8_t salt[FS_PASSWORD_SALT],
                               fs_password *out);

    /** SHA-256 (FIPS 180-4). */
    void fs_sha256(const void *data, size_t length, uint8_t digest[32]);

    /** PBKDF2 (RFC 8018) with HMAC-SHA256, its first 32 bytes. */
    void fs_pbkdf2_sha256(const void *password, size_t length, const void *salt, size_t salt_length,
                          uint32_t iterations, uint8_t key[32]);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_FS_PASSWORD_H