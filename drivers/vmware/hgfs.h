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
 * @file hgfs.h
 * @brief VMware's Host-Guest File System protocol (HGFS), the client's side: its version 3 requests, in a version 4
 * session where the host offers one (D399).
 *
 * A request is a header and its operation's arguments, all little-endian and packed; the reply, its header and the
 * results. Version 4's header (52 bytes, its op field at offset 4 set to 0xFF so that older hosts tell it from theirs)
 * carries the session CREATE_SESSION_V4 opened, and its replies the status; without a session, the 8-byte header of
 * versions 1 to 3, a request ID and the op, and its reply's ID and status. Either way the operations are version 3's:
 * OPEN, READ, WRITE, CLOSE, SEARCH_OPEN, SEARCH_READ (one entry a call, by its index), SEARCH_CLOSE, GETATTR, SETATTR,
 * CREATE_DIR, DELETE_FILE, DELETE_DIR, RENAME and QUERY_VOLUME_INFO, each with its _V3 op number.
 *
 * Names are HGFS's cross-platform names: UTF-8 components separated by a zero byte, the share's name first, and the
 * empty name the host's root, which lists the shares. hgfs.c takes paths with backslashes between their components,
 * "share\dir\file", and makes them so. Times are Windows', 100-nanosecond units since 1601, UTC.
 *
 * The packets go through a transport, VMware's guest RPC on the driver ("f " and the packet, answered by "1 " and the
 * reply), a fake host in the tests: the client's buffer keeps HGFS_HEADROOM bytes before the packet for its prefix.
 */

#ifndef DOS64_VMWARE_HGFS_H
#define DOS64_VMWARE_HGFS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define HGFS_HEADROOM   8      ///< Bytes before the packet the transport may write in.
#define HGFS_PACKET_MAX 6144   ///< A packet every host takes, but for READ's and WRITE's.
#define HGFS_LARGE_MAX  63488  ///< A READ or WRITE packet every host since Workstation 6 takes: 15 pages and 2048.
#define HGFS_HEADER_V4  52
#define HGFS_HEADER_V1  8
#define HGFS_NAME_MAX   4096  ///< A path, at most, in UTF-8.

/// The operations, as their numbers go on the wire.
#define HGFS_OP_OPEN_V3              24
#define HGFS_OP_READ_V3              25
#define HGFS_OP_WRITE_V3             26
#define HGFS_OP_CLOSE_V3             27
#define HGFS_OP_SEARCH_OPEN_V3       28
#define HGFS_OP_SEARCH_READ_V3       29
#define HGFS_OP_SEARCH_CLOSE_V3      30
#define HGFS_OP_GETATTR_V3           31
#define HGFS_OP_SETATTR_V3           32
#define HGFS_OP_CREATE_DIR_V3        33
#define HGFS_OP_DELETE_FILE_V3       34
#define HGFS_OP_DELETE_DIR_V3        35
#define HGFS_OP_RENAME_V3            36
#define HGFS_OP_QUERY_VOLUME_INFO_V3 37
#define HGFS_OP_CREATE_SESSION_V4    41
#define HGFS_OP_DESTROY_SESSION_V4   42
#define HGFS_OP_NEW_HEADER           0xFF

/// The statuses, as the host gives them; the last two are the client's own.
#define HGFS_STATUS_SUCCESS                 0
#define HGFS_STATUS_NO_SUCH_FILE_OR_DIR     1
#define HGFS_STATUS_INVALID_HANDLE          2
#define HGFS_STATUS_OPERATION_NOT_PERMITTED 3
#define HGFS_STATUS_FILE_EXISTS             4
#define HGFS_STATUS_NOT_DIRECTORY           5
#define HGFS_STATUS_DIR_NOT_EMPTY           6
#define HGFS_STATUS_PROTOCOL_ERROR          7
#define HGFS_STATUS_ACCESS_DENIED           8
#define HGFS_STATUS_INVALID_NAME            9
#define HGFS_STATUS_GENERIC_ERROR           10
#define HGFS_STATUS_SHARING_VIOLATION       11
#define HGFS_STATUS_NO_SPACE                12
#define HGFS_STATUS_OPERATION_NOT_SUPPORTED 13
#define HGFS_STATUS_NAME_TOO_LONG           14
#define HGFS_STATUS_INVALID_PARAMETER       15
#define HGFS_STATUS_NOT_SAME_DEVICE         16
#define HGFS_STATUS_STALE_SESSION           17
#define HGFS_STATUS_TOO_MANY_SESSIONS       18
#define HGFS_STATUS_TRANSPORT_ERROR         19
#define HGFS_STATUS_LOST                    0x10000  ///< The transport failed: no reply came.
#define HGFS_STATUS_BAD_REPLY               0x10001  ///< The reply is too short, or not the request's.

/// File types.
#define HGFS_FILE_TYPE_REGULAR   0
#define HGFS_FILE_TYPE_DIRECTORY 1
#define HGFS_FILE_TYPE_SYMLINK   2

/// OPEN's modes and what it does with a file that is there or not.
#define HGFS_OPEN_MODE_READ_ONLY  0
#define HGFS_OPEN_MODE_WRITE_ONLY 1
#define HGFS_OPEN_MODE_READ_WRITE 2
#define HGFS_OPEN                 0  ///< Opens it; fails when there is none.
#define HGFS_OPEN_EMPTY           1  ///< Opens it and empties it; fails when there is none.
#define HGFS_OPEN_CREATE          2  ///< Opens it, or creates it.
#define HGFS_OPEN_CREATE_SAFE     3  ///< Creates it; fails when it is there.
#define HGFS_OPEN_CREATE_EMPTY    4  ///< Creates it, or opens it and empties it.

/// Permission bits.
#define HGFS_PERM_READ  4
#define HGFS_PERM_WRITE 2
#define HGFS_PERM_EXEC  1

/// The attribute flags, Windows' attributes.
#define HGFS_ATTR_HIDDEN        (1u << 0)
#define HGFS_ATTR_SYSTEM        (1u << 1)
#define HGFS_ATTR_ARCHIVE       (1u << 2)
#define HGFS_ATTR_HIDDEN_FORCED (1u << 3)  ///< Hidden as a Unix host's dot file is, not by an attribute.
#define HGFS_ATTR_READONLY      (1u << 8)

/// Which of an attribute's fields are given.
#define HGFS_ATTR_VALID_TYPE            (1u << 0)
#define HGFS_ATTR_VALID_SIZE            (1u << 1)
#define HGFS_ATTR_VALID_CREATE_TIME     (1u << 2)
#define HGFS_ATTR_VALID_ACCESS_TIME     (1u << 3)
#define HGFS_ATTR_VALID_WRITE_TIME      (1u << 4)
#define HGFS_ATTR_VALID_CHANGE_TIME     (1u << 5)
#define HGFS_ATTR_VALID_SPECIAL_PERMS   (1u << 6)
#define HGFS_ATTR_VALID_OWNER_PERMS     (1u << 7)
#define HGFS_ATTR_VALID_GROUP_PERMS     (1u << 8)
#define HGFS_ATTR_VALID_OTHER_PERMS     (1u << 9)
#define HGFS_ATTR_VALID_FLAGS           (1u << 10)
#define HGFS_ATTR_VALID_EFFECTIVE_PERMS (1u << 17)

/// OPEN's fields given, and its share access, Windows' FILE_SHARE_*.
#define HGFS_OPEN_VALID_MODE         (1u << 0)
#define HGFS_OPEN_VALID_FLAGS        (1u << 1)
#define HGFS_OPEN_VALID_OWNER_PERMS  (1u << 3)
#define HGFS_OPEN_VALID_FILE_ATTR    (1u << 6)
#define HGFS_OPEN_VALID_SHARE_ACCESS (1u << 9)
#define HGFS_OPEN_VALID_FILE_NAME    (1u << 11)
#define HGFS_SHARE_READ              1u
#define HGFS_SHARE_WRITE             2u
#define HGFS_SHARE_DELETE            4u

/// A name's flags: the handle stands for it.
#define HGFS_FILE_NAME_USE_FILE_DESC 1u

/// The hints of SETATTR and RENAME.
#define HGFS_ATTR_HINT_USE_FILE_DESC         (1u << 2)
#define HGFS_RENAME_HINT_NO_REPLACE_EXISTING (1u << 2)

/// CREATE_DIR's fields given.
#define HGFS_CREATE_DIR_VALID_OWNER_PERMS (1u << 1)
#define HGFS_CREATE_DIR_VALID_FILE_NAME   (1u << 4)
#define HGFS_CREATE_DIR_VALID_FILE_ATTR   (1u << 5)

/// CREATE_SESSION's flag: the largest packet is given.
#define HGFS_SESSION_MAXPACKETSIZE_VALID 1u

    /** A file's attributes. */
    typedef struct
    {
        uint64_t mask;  ///< HGFS_ATTR_VALID_*.
        uint32_t type;  ///< HGFS_FILE_TYPE_*.
        uint64_t size;
        uint64_t created, accessed, written, changed;  ///< Windows' times; 0 when not given.
        uint8_t  special_perms, owner_perms, group_perms, other_perms;
        uint64_t flags;  ///< HGFS_ATTR_*.
        uint32_t effective_perms;
    } hgfs_attr;

    /** A transport: one request, @p length bytes at @p packet, and its reply in its place, @p size bytes at most. */
    typedef struct
    {
        bool (*call)(void *context, uint8_t *packet, size_t length, size_t size, size_t *reply_length);
        void *context;
    } hgfs_transport;

    typedef struct
    {
        hgfs_transport transport;
        uint8_t       *packet;   ///< The buffer's, after its headroom.
        size_t         size;     ///< Bytes at @c packet.
        bool           session;  ///< A version 4 session is open: its header is spoken.
        uint64_t       session_id;
        uint32_t       max_packet;  ///< The largest packet the host takes.
        uint32_t       io_max;      ///< The most a READ or WRITE moves.
        uint32_t       next_id;
    } hgfs_client;

    /**
     * Makes a client of @p transport, whose packets are built in @p buffer, @p size bytes, HGFS_HEADROOM of them kept
     * before the packet. Speaks version 1 to 3's header until hgfs_create_session() opens a session.
     */
    void hgfs_init(hgfs_client *client, const hgfs_transport *transport, uint8_t *buffer, size_t size);

    /**
     * Opens a version 4 session, whose header the requests carry from then on: HGFS_STATUS_SUCCESS, or the host's
     * refusal, after which the older header is spoken.
     */
    uint32_t hgfs_create_session(hgfs_client *client);

    /** Closes the session. */
    void hgfs_destroy_session(hgfs_client *client);

    /**
     * Opens @p path for @p mode (HGFS_OPEN_MODE_*) as @p flags says (HGFS_OPEN*), letting others do what @p share
     * says (HGFS_SHARE_*), a new file given @p attributes (HGFS_ATTR_*) and @p owner_perms: its handle in @p handle.
     */
    uint32_t hgfs_open(hgfs_client *client, const char *path, uint32_t mode, uint32_t flags, uint32_t share,
                       uint64_t attributes, uint8_t owner_perms, uint32_t *handle);

    /** Reads at most client->io_max bytes at @p offset: @p done gets those read, 0 at the end. */
    uint32_t hgfs_read(hgfs_client *client, uint32_t handle, uint64_t offset, void *data, uint32_t length,
                       uint32_t *done);

    /** Writes at most client->io_max bytes at @p offset: @p done gets those written. */
    uint32_t hgfs_write(hgfs_client *client, uint32_t handle, uint64_t offset, const void *data, uint32_t length,
                        uint32_t *done);

    uint32_t hgfs_close(hgfs_client *client, uint32_t handle);

    /** Opens a directory's listing; "" lists the host's shares. */
    uint32_t hgfs_search_open(hgfs_client *client, const char *path, uint32_t *search);

    /**
     * The entry of index @p index of the listing: its name in @p name, @p size bytes, and @p attr; an empty name when
     * the listing has no more.
     */
    uint32_t hgfs_search_read(hgfs_client *client, uint32_t search, uint32_t index, hgfs_attr *attr, char *name,
                              size_t size);

    uint32_t hgfs_search_close(hgfs_client *client, uint32_t search);

    uint32_t hgfs_getattr(hgfs_client *client, const char *path, hgfs_attr *attr);

    /** Sets what @p attr's mask gives of @p path, or of the open file @p handle when @p path is NULL. */
    uint32_t hgfs_setattr(hgfs_client *client, const char *path, uint32_t handle, const hgfs_attr *attr);

    uint32_t hgfs_create_dir(hgfs_client *client, const char *path, uint64_t attributes);

    /** Deletes a file, or an empty directory when @p directory. */
    uint32_t hgfs_delete(hgfs_client *client, const char *path, bool directory);

    /** Renames @p from to @p to, which must not be there. */
    uint32_t hgfs_rename(hgfs_client *client, const char *from, const char *to);

    /** The bytes free and in all of the volume @p path is on. */
    uint32_t hgfs_query_volume(hgfs_client *client, const char *path, uint64_t *free_bytes, uint64_t *total_bytes);

    /** A status's name, for the log. */
    const char *hgfs_status_name(uint32_t status);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_VMWARE_HGFS_H