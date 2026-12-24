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
 * @file nfsfs.h
 * @brief An NFSv3 or NFSv4 export as a DOS64 volume: lib/fs's driver interface on an NFS client, for drivers/fs's
 * adapter (D397).
 *
 * The volume is given a client connected to the server's NFS port and the export's root handle, and makes each call of
 * lib/fs's interface NFSv3's, or NFSv4.0's or 4.1's: names found without regard to case in the directories' listings,
 * with 8.3 aliases, attributes from the modes and the user and groups of NFS.INI, symbolic links followed within the
 * export, unstable writes committed at each file's close, NLM's locks or NFSv4's own, and DOS's sharing modes among the
 * opens of DOS64's own and, in NFSv4, as the server's share reservations.
 */

#ifndef DOS64_NFS_NFSFS_H
#define DOS64_NFS_NFSFS_H

#include <fs/fs.h>

#include "nfs4.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define NFSFS_PATH_MAX 1024  ///< A path below the export, as the server names it, at most.

    /** What the volume needs besides its client. */
    typedef struct
    {
        void *(*allocate)(size_t size);
        void (*free)(void *pointer);

        /** UTC seconds as the local time DOS keeps, and back; NULL keeps UTC. */
        int64_t (*to_local)(int64_t seconds);
        int64_t (*from_local)(int64_t seconds);

        /** Connects the NFS client again after its connection was lost: false when it cannot. May be NULL. */
        bool (*reconnect)(void *context);

        /** The client of the server's lock manager, connected at its first use: NULL when the server has none. */
        oncrpc_client *(*lock_manager)(void *context);

        /** The process that calls, whose locks are its own: FSH_QSYSINFO's QSI_PROCID. */
        uint64_t (*process)(void *context);

        /** Waits @p milliseconds, before a lock is asked for again in the server's grace period. May be NULL. */
        void (*wait)(void *context, uint32_t milliseconds);

        /** Tells the log @p message. May be NULL. */
        void (*log)(void *context, const char *message);

        /** Called when the volume is unmounted, to end the connections; may be NULL. */
        void (*unmounted)(void *context);
        void *context;
    } nfsfs_host;

    /** The export, and what NFS.INI said of it. */
    typedef struct
    {
        const char  *server;       ///< As NET USE named it: the key of the sharing modes, with the file's handle.
        const char  *export_path;  ///< As MOUNT named it, from which symbolic links' absolute targets start.
        const char  *machine;      ///< NLM's caller name, and its owners'.
        nfs3_fh      root;
        uint32_t     uid, gid;
        uint32_t     groups[ONCRPC_GROUPS_MAX];
        uint32_t     group_count;
        bool         hide_dot_files;
        bool         sync;        ///< Every write FILE_SYNC.
        uint32_t     read_size;   ///< The most a READ asks for: FSINFO's rtmax, as the client's buffers allow.
        uint32_t     write_size;  ///< The most a WRITE sends: FSINFO's wtmax, as the buffers allow.
        int32_t      state;       ///< NLM's state number: odd, growing from boot to boot.
        nfs4_client *v4;          ///< NFSv4's client, established, on the volume's connection: NULL for NFSv3.
    } nfsfs_options;

    /** The NFS driver: its mount() is not used, as volumes are made by nfsfs_mount(). */
    extern const fs_driver nfsfs_driver;

    /**
     * Makes a volume of the export @p options names on @p client, which it keeps using until it is unmounted: NFSv3's
     * calls on it, or NFSv4's through @p options's v4, whose rpc it is.
     */
    fs_status nfsfs_mount(oncrpc_client *client, const nfsfs_options *options, const nfsfs_host *host,
                          fs_volume **volume);

    /**
     * The fs_status of @p status, an nfsstat3 or nfsstat4 or NFS3_E_RPC plus an oncrpc_status: FS_LOCKED for a refused
     * access.
     */
    fs_status nfsfs_status(uint32_t status);

    /**
     * The DOS error the volume's last call failed with that lib/fs has no status for, such as ERROR_NOT_SAME_DEVICE,
     * which it gave drivers/fs's adapter as FS_IO_ERROR, then forgotten: 0 for none.
     */
    int nfsfs_take_error(void);

    /**
     * Commits what @p file wrote unstably: 0, or a DOS error, ERROR_WRITE_FAULT when the server's write verifier
     * changed since the first such write (it restarted and lost what it had not written).
     */
    int nfsfs_commit(fs_file *file);

    /** The file's size and times as the server has them now, which its open revalidated. */
    void nfsfs_attributes(fs_file *file, uint64_t *size, fs_time *created, fs_time *modified, fs_time *accessed);

    /** Lets @p process's locks on @p file go, as its last handle of the file closes. */
    void nfsfs_unlock_process(fs_file *file, uint64_t process);

    /** Whether the next open writes every write FILE_SYNC: OPEN_FLAGS_WRITE_THROUGH, which lib/fs's open has not. */
    void nfsfs_write_through_next(bool write_through);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NFS_NFSFS_H