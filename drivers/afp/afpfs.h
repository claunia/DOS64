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
 * @file afpfs.h
 * @brief An AFP volume as a DOS64 volume: lib/fs's driver interface on an AFP session, for drivers/fs's adapter (D398).
 *
 * The volume is given a logged-on session with the volume open, and makes each call of lib/fs's interface AFP's:
 * catalog nodes by directory ID and the name the server spells, names found without regard to case in the
 * directories' listings, with 8.3 aliases; data forks only, the resource fork and the Finder information kept; DOS's
 * sharing modes as FPOpenFork's deny modes; byte-range locks checked among DOS64's own opens, then the server's.
 */

#ifndef DOS64_AFP_AFPFS_H
#define DOS64_AFP_AFPFS_H

#include <fs/fs.h>

#include "afpcall.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define AFPFS_PATH_MAX 1024  ///< A path below the volume, UTF-8, at most.

    /** What the volume needs besides its session. */
    typedef struct
    {
        void *(*allocate)(size_t size);
        void (*free)(void *pointer);

        /** UTC seconds as the local time DOS keeps, and back; NULL keeps UTC. */
        int64_t (*to_local)(int64_t seconds);
        int64_t (*from_local)(int64_t seconds);

        /**
         * Tells that a call is on the session (@p busy true) or has ended: the tickles leave a busy session alone, and
         * the server's attentions are taken at the end. May be NULL.
         */
        void (*busy)(void *context, bool busy);

        /**
         * Connects and logs on again after the connection was lost: false when it cannot. @p volume gets the volume's
         * ID in the new session, @p kept whether the old session's open forks and locks came with it. May be NULL.
         */
        bool (*reconnect)(void *context, uint16_t *volume, bool *kept);

        /** The process that calls, whose locks are its own: FSH_QSYSINFO's QSI_PROCID. */
        uint64_t (*process)(void *context);

        /** Tells the log @p message. May be NULL. */
        void (*log)(void *context, const char *message);

        /** Called when the volume is unmounted, to log off and end the connection; may be NULL. */
        void (*unmounted)(void *context);
        void *context;
    } afpfs_host;

    /** The volume. */
    typedef struct
    {
        const char *server;      ///< As NET USE named it, for the log.
        const char *label;       ///< The volume's name, UTF-8: the drive's label.
        const char *path;        ///< The directory below the volume that is the drive's root, '/' between names; "".
        uint16_t    volume;      ///< FPOpenVol's ID.
        uint16_t    attributes;  ///< The volume's, AFP_VOL_*.
        int32_t     created;     ///< The volume's creation date, which the serial number is made from.
        int64_t     offset;      ///< The server's clock less DOS64's UTC, in seconds.
    } afpfs_options;

    /** The AFP driver: its mount() is not used, as volumes are made by afpfs_mount(). */
    extern const fs_driver afpfs_driver;

    /** Makes a volume of the AFP volume @p options names on @p client, which it keeps using until it is unmounted. */
    fs_status afpfs_mount(afp_client *client, const afpfs_options *options, const afpfs_host *host, fs_volume **volume);

    /** The fs_status of an AFP call's @p result: FS_LOCKED for a refused access. */
    fs_status afpfs_status(int32_t result);

    /**
     * The DOS error the volume's last call failed with that lib/fs has no status for, such as
     * ERROR_TOO_MANY_OPEN_FILES, which it gave drivers/fs's adapter as FS_IO_ERROR, then forgotten: 0 for none.
     */
    int afpfs_take_error(void);

    /** FPFlushFork of @p file: 0, or a DOS error. */
    int afpfs_commit(fs_file *file);

    /** The file's size and times as the server has them, which its open read. */
    void afpfs_attributes(fs_file *file, uint64_t *size, fs_time *created, fs_time *modified, fs_time *accessed);

    /** Lets @p process's locks on @p file go, as its last handle of the file closes. */
    void afpfs_unlock_process(fs_file *file, uint64_t process);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_AFP_AFPFS_H