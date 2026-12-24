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
 * @file passwords.h
 * @brief The passwords of files and directories, as DR-DOS 6 checks them (D239).
 *
 * A program gives a password after a ';' at the end of a name, "FILE.TXT;SECRET" or "\DIR;SECRET\FILE.TXT", unless an
 * entry has that name with the ';'. Each directory a path goes through needs its password to be read, unless it is the
 * current directory of its drive or above it; the last name needs it for what it is used for. The global password is
 * tried for every entry whose own password was not given. These functions use the volumes alone, so the host tests
 * run them on images; vfs.c and the system calls give them the drive's current directory and the global password.
 */

#ifndef DOS64_KERNEL_FS_PASSWORDS_H
#define DOS64_KERNEL_FS_PASSWORDS_H

#include <stdbool.h>
#include <stddef.h>

#include <fs/fs.h>
#include <fs/password.h>

#define PASSWORDS_GIVEN 8    ///< Directories of a path that may be given a password.
#define PASSWORDS_NAME  256  ///< Bytes of the name of such a directory, with its terminator.

/** The passwords a path gave after its names. Only the first FS_DRDOS_PASSWORD_LENGTH characters count. */
typedef struct
{
    char last[FS_DRDOS_PASSWORD_LENGTH + 1];  ///< After the last name, which may be a pattern; "" when none.
    int  count;

    struct
    {
        char name[PASSWORDS_NAME];
        char password[FS_DRDOS_PASSWORD_LENGTH + 1];
    } directories[PASSWORDS_GIVEN];  ///< After the names of directories on the way.
} passwords_given;

/**
 * Takes the passwords given after ';' out of @p path, writing the path without them to @p clean (@p size bytes). A
 * name with a ';' keeps it when @p exists, given the path up to it, says there is such an entry. False when the path
 * does not fit.
 */
bool passwords_split(const char *path, char *clean, size_t size, passwords_given *given,
                     bool (*exists)(void *context, const char *path), void *context);

/**
 * A volume as the passwords reach it: through the file system's driver, whatever it is. Paths are from the volume's
 * root, "\\DIR\\NAME".
 */
typedef struct
{
    void *context;
    bool  drdos;  ///< The volume keeps DR-DOS's passwords in its entries, rather than in FS_PASSWORD_FILE.

    /** Finds the entry of a path, with its long and short names as the disk has them; the root is a directory. */
    fs_status (*lookup)(void *context, const char *path, fs_entry *entry);

    /** Reads a whole file into memory @c release frees: FS_NOT_FOUND when there is none. */
    fs_status (*read)(void *context, const char *path, uint8_t **data, size_t *size);

    /** Writes a whole file, made hidden and system when new; @p size 0 deletes it. */
    fs_status (*write)(void *context, const char *path, const uint8_t *data, size_t size);

    /** Gives an entry DR-DOS's password: its hash and rights, 0 removing it. */
    fs_status (*set_drdos)(void *context, const char *path, uint16_t hash, uint16_t rights);

    void *(*allocate)(size_t size);
    void (*release)(void *pointer);
} passwords_volume;

/**
 * Whether @p path, from the root of @p volume ("\\DIR\\NAME"), may be used: its directories gone through, and its
 * last name, if it exists, for @p needs (FS_DRDOS_NEEDS_*, 0 for nothing; reading a directory is going into it, which
 * its current directory needs no password for). The directories take the passwords @p given after their names, the
 * last name @p last, which the caller gives when that name was typed last, and every one @p global, the global
 * password; any may be NULL. @p current is the drive's current directory. FS_BAD_PASSWORD when a password is needed
 * and was not given, FS_OK otherwise: a name that is not there is left to the caller, which looks for it anyway.
 */
fs_status passwords_check(const passwords_volume *volume, const char *path, const char *current, uint16_t needs,
                          const passwords_given *given, const char *last, const char *global);

/** The password of what @p path names; rights 0 when it has none, as the root never has. */
fs_status passwords_get(const passwords_volume *volume, const char *path, fs_password *out);

/**
 * Gives what @p path names @p password with @p rights, or removes its password with rights 0; @p salt, random, is
 * used where the volume keeps salted hashes. FS_NAME_INVALID for a blank password, the root and FS_PASSWORD_FILE.
 */
fs_status passwords_set(const passwords_volume *volume, const char *path, uint16_t rights, const char *password,
                        const uint8_t salt[FS_PASSWORD_SALT]);

/** Gives the password of what @p path names the level @p rights; FS_NOT_FOUND when it has none. */
fs_status passwords_set_level(const passwords_volume *volume, const char *path, uint16_t rights);

/**
 * Moves the password of the entry @p name of directory @p from to @p new_name of directory @p to, as it was renamed or
 * moved; with @p to NULL forgets it, as it was deleted. On volumes with DR-DOS's fields the entry took it along.
 */
fs_status passwords_move(const passwords_volume *volume, const char *from, const char *name, const char *to,
                         const char *new_name);

#endif  // DOS64_KERNEL_FS_PASSWORDS_H