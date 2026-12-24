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
 * @file mount.h
 * @brief MOUNT version 3 (RFC 1813's appendix I): an export's root file handle, its list, and its unmounting (D397).
 *
 * Calls on a client connected to the server's MOUNT port, which rpcbind gives (program 100005, version 3). MNT gives
 * the export's root handle and the authentication flavours the server takes for it; UMNT tells the server the client
 * is done with it; EXPORT lists the exports and the groups of clients each is offered to. Each returns a mountstat3,
 * whose numbers are nfsstat3's (MNT3_OK is NFS3_OK, MNT3ERR_ACCES NFS3ERR_ACCES, and so on), or NFS3_E_RPC plus the
 * oncrpc_status of a call that failed below MOUNT, so that nfs3_error() makes any of them a DOS error.
 */

#ifndef DOS64_NFS_MOUNT_H
#define DOS64_NFS_MOUNT_H

#include "nfs3.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define MOUNT_PROGRAM 100005
#define MOUNT_VERSION 3

#define MOUNTPROC3_NULL    0
#define MOUNTPROC3_MNT     1
#define MOUNTPROC3_DUMP    2
#define MOUNTPROC3_UMNT    3
#define MOUNTPROC3_UMNTALL 4
#define MOUNTPROC3_EXPORT  5

#define MOUNT_PATH_MAX   1024  ///< MNTPATHLEN: an export's path, at most.
#define MOUNT_NAME_MAX   255   ///< MNTNAMLEN: a group's name, at most.
#define MOUNT_FLAVORS    8     ///< Authentication flavours of MNT's reply kept; any more are passed over.
#define MOUNT_GROUPS_MAX 512   ///< The groups of an export, as EXPORT gives them to its callback, at most.

/// RPCSEC_GSS's flavour, which a server that takes only Kerberos lists alone.
#define MOUNT_AUTH_RPCSEC_GSS 6

    /** MNT's results: the export's root, and the flavours the server takes for it, in its order of preference. */
    typedef struct
    {
        nfs3_fh  root;
        uint32_t flavors[MOUNT_FLAVORS];
        uint32_t flavor_count;
    } mount_result;

    /**
     * What EXPORT gives each export to: its path, and the groups of clients it is offered to, separated by commas
     * (empty for every client, cut at MOUNT_GROUPS_MAX - 1 bytes); false stops reading the rest.
     */
    typedef bool (*mount_export_fn)(void *context, const char *path, const char *groups);

    /** NULL: the server answers. */
    uint32_t mount_null(oncrpc_client *client);

    /** MNT of @p path, as the server names its exports, case and all. */
    uint32_t mount_mnt(oncrpc_client *client, const char *path, mount_result *result);

    /** UMNT of @p path. */
    uint32_t mount_umnt(oncrpc_client *client, const char *path);

    /** EXPORT: each export given to @p fn. */
    uint32_t mount_export(oncrpc_client *client, mount_export_fn fn, void *context);

    /** Whether @p result's flavours have @p flavor; a server that lists none takes AUTH_NONE and AUTH_SYS. */
    bool mount_takes_flavor(const mount_result *result, uint32_t flavor);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NFS_MOUNT_H