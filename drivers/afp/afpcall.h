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
 * @file afpcall.h
 * @brief AFP's volume, directory, file and fork commands, AFP 3's and AFP 2's (D398).
 *
 * Each call is one request on a logged-on session, or a few for reads and writes larger than the server takes at
 * once. Catalog nodes are named by a directory ID and one name of that directory, the name as the server spells it
 * (afpname.h converts it): UTF-8, decomposed, on AFP 3, a Long Name in the Macintosh encoding on AFP 2; an empty name
 * is the directory itself. Calls give AFP's result code, or one of logon.h's AFP_E_* for what failed here.
 */

#ifndef DOS64_AFP_AFPCALL_H
#define DOS64_AFP_AFPCALL_H

#include <nls/macencoding.h>
#include "afpsrv.h"
#include "dsi.h"
#include "logon.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define AFP_E_VOLUME_PASSWORD 0x20010  ///< FPOpenVol refused a volume that has a password: ask for it.
#define AFP_E_OUT_OF_RANGE    0x20011  ///< An offset or length AFP 2's 32 bits cannot carry.

#define AFP_NAME_MAX        765  ///< A name as a server spells it, in bytes: 255 UTF-16 units of UTF-8.
#define AFP_LONG_NAME_MAX   31   ///< An AFP 2 Long Name, in bytes.
#define AFP_VOLUME_NAME_MAX 255  ///< A volume's name, a Pascal string.
#define AFP_REQUEST_MAX     (2 * (AFP_NAME_MAX + 8) + 32)  ///< The longest request: FPMoveAndRename's two names.

    /** A session's state for the calls: its DSI session, version and names. */
    typedef struct
    {
        dsi_session *dsi;
        afp_version  version;
        uint32_t     encoding_hint;    ///< AFP 3's names' text encoding hint: the Macintosh encoding of the code page.
        const nls_mac_encoding *mac;   ///< AFP 2's names' encoding, the one nearest the code page; NULL: Mac Roman.
        const nls_dbcs         *dbcs;  ///< Its code page's pairs, for the double-byte ones; NULL: those registered.
        uint8_t                 request[AFP_REQUEST_MAX];
    } afp_client;

    /** A volume of FPGetSrvrParms' list. */
    typedef struct
    {
        uint8_t flags;                          ///< AFP_SRVR_VOLUME_*.
        uint8_t length;                         ///< Of @c name, in bytes.
        char    name[AFP_VOLUME_NAME_MAX + 1];  ///< As the server spells it, terminated.
    } afp_volume_name;

    /** A volume's parameters, from FPOpenVol or FPGetVolParms: those of the bitmap asked for. */
    typedef struct
    {
        uint16_t id;
        uint16_t attributes;  ///< AFP_VOL_* attributes.
        uint16_t signature;   ///< AFP_VOL_FLAT, AFP_VOL_FIXED_DIRID or AFP_VOL_VARIABLE_DIRID.
        int32_t  created, modified, backup;
        uint64_t bytes_free, bytes_total;  ///< The 64-bit counts where the bitmap asks for them, else the 32-bit ones.
        uint32_t block_size;
        uint8_t  name_length;
        char     name[AFP_VOLUME_NAME_MAX + 1];
    } afp_volume;

    /** A file's or directory's parameters: those of the bitmap asked for. */
    typedef struct
    {
        bool     directory;
        uint16_t attributes;  ///< AFP_ATTR_*.
        uint32_t parent_id, node_id;
        int32_t  created, modified, backup;
        uint8_t  finder_info[32];
        uint64_t data_length, resource_length;  ///< Files: the 64-bit lengths where asked for, else the 32-bit ones.
        uint32_t offspring;                     ///< Directories: files and directories in it.
        uint32_t owner_id, group_id, access_rights;
        uint32_t unix_uid, unix_gid, unix_mode, unix_access;  ///< FPUnixPrivs: its user's rights in @c unix_access.
        uint16_t name_length;                                 ///< Of @c name, in bytes.
        char     name[AFP_NAME_MAX + 1];  ///< The UTF-8 or Long Name asked for, as the server spells it, terminated.
    } afp_entry;

    /** Takes one entry of a directory's listing: false stops the listing there. */
    typedef bool (*afp_entry_callback)(void *context, const afp_entry *entry);

    /** The bitmaps AFP.IFS asks for: everything it shows and keeps, and the version's name and lengths. */
    uint16_t afp_file_bitmap(const afp_client *client, bool unix_privileges);
    uint16_t afp_dir_bitmap(const afp_client *client, bool unix_privileges);
    uint16_t afp_volume_bitmap(const afp_client *client);

    /** FPGetSrvrParms: the server's clock and up to @p max of its volumes; @p count gets how many it has. */
    int32_t afp_get_srvr_parms(afp_client *client, int32_t *server_time, afp_volume_name *volumes, size_t max,
                               size_t *count);

    /**
     * FPOpenVol of @p volume, with @p password (at most 8 bytes, or NULL) when the volume has one. A refusal of a
     * volume FPGetSrvrParms marked with a password is AFP_E_VOLUME_PASSWORD, so that the caller asks for it.
     */
    int32_t afp_open_vol(afp_client *client, const afp_volume_name *volume, uint16_t bitmap, const uint8_t *password,
                         size_t password_length, afp_volume *out);

    /** FPCloseVol. */
    int32_t afp_close_vol(afp_client *client, uint16_t volume);

    /** FPGetVolParms. */
    int32_t afp_get_vol_parms(afp_client *client, uint16_t volume, uint16_t bitmap, afp_volume *out);

    /** FPFlush: the volume's changes written. */
    int32_t afp_flush(afp_client *client, uint16_t volume);

    /**
     * Lists directory @p dir from offspring @p start (from 1), at most @p count entries, with FPEnumerateExt2 (AFP 3.1
     * and later), FPEnumerateExt (3.0) or FPEnumerate (AFP 2); @p got gets how many came. AFP_OBJECT_NOT_FOUND when
     * there are no more.
     */
    int32_t afp_enumerate(afp_client *client, uint16_t volume, uint32_t dir, uint32_t start, uint16_t count,
                          uint16_t file_bitmap, uint16_t dir_bitmap, afp_entry_callback callback, void *context,
                          uint16_t *got);

    /** FPGetFileDirParms of @p name in @p dir. */
    int32_t afp_get_file_dir_parms(afp_client *client, uint16_t volume, uint32_t dir, const char *name, size_t length,
                                   uint16_t file_bitmap, uint16_t dir_bitmap, afp_entry *out);

    /**
     * FPSetFileDirParms, FPSetFileParms or FPSetDirParms (@p command): the parameters of @p bitmap from @p in, which
     * are the attributes (with AFP_ATTR_SET_CLEAR to set the bits, without it to clear them), the dates, the Finder
     * information, FPUnixPrivs, and a directory's owner, group and access rights.
     */
    int32_t afp_set_parms(afp_client *client, uint8_t command, uint16_t volume, uint32_t dir, const char *name,
                          size_t length, uint16_t bitmap, const afp_entry *in);

    /** FPOpenFork of the data fork, with @p access (AFP_ACCESS_*): @p fork gets its reference. */
    int32_t afp_open_fork(afp_client *client, uint16_t volume, uint32_t dir, const char *name, size_t length,
                          uint16_t access, uint16_t bitmap, uint16_t *fork, afp_entry *out);

    /** FPCloseFork. */
    int32_t afp_close_fork(afp_client *client, uint16_t fork);

    /** FPFlushFork. */
    int32_t afp_flush_fork(afp_client *client, uint16_t fork);

    /**
     * Reads @p count bytes at @p offset with FPReadExt (AFP 3) or FPRead (AFP 2), as many requests as the session's
     * buffer needs; @p got gets the bytes read, fewer at the fork's end, which is no error.
     */
    int32_t afp_read(afp_client *client, uint16_t fork, uint64_t offset, void *data, size_t count, size_t *got);

    /**
     * Writes @p count bytes at @p offset with FPWriteExt (AFP 3) or FPWrite (AFP 2), as many requests as the server's
     * quantum needs; @p written gets the bytes written.
     */
    int32_t afp_write(afp_client *client, uint16_t fork, uint64_t offset, const void *data, size_t count,
                      size_t *written);

    /** FPGetForkParms. */
    int32_t afp_get_fork_parms(afp_client *client, uint16_t fork, uint16_t bitmap, afp_entry *out);

    /** FPSetForkParms: the data fork's length, 64-bit on AFP 3, 32-bit on AFP 2. */
    int32_t afp_set_fork_length(afp_client *client, uint16_t fork, uint64_t length);

    /**
     * FPByteRangeLockExt (AFP 3) or FPByteRangeLock (AFP 2): locks, or with @p unlock unlocks, @p length bytes at
     * @p offset from the fork's start, never waiting.
     */
    int32_t afp_byte_range_lock(afp_client *client, uint16_t fork, bool unlock, uint64_t offset, uint64_t length);

    /** FPCreateFile: a soft create, or with @p hard one that replaces a file of the same name. */
    int32_t afp_create_file(afp_client *client, uint16_t volume, uint32_t dir, const char *name, size_t length,
                            bool hard);

    /** FPCreateDir: @p id gets the new directory's ID. */
    int32_t afp_create_dir(afp_client *client, uint16_t volume, uint32_t dir, const char *name, size_t length,
                           uint32_t *id);

    /** FPDelete: a file, both forks, or an empty directory. */
    int32_t afp_delete(afp_client *client, uint16_t volume, uint32_t dir, const char *name, size_t length);

    /** FPMoveAndRename: @p name of @p dir moved into @p to, named @p new_name (or its name, when it is empty). */
    int32_t afp_move_and_rename(afp_client *client, uint16_t volume, uint32_t dir, const char *name, size_t length,
                                uint32_t to, const char *new_name, size_t new_length);

    /** FPRename: @p name of @p dir renamed @p new_name, in the same directory. */
    int32_t afp_rename(afp_client *client, uint16_t volume, uint32_t dir, const char *name, size_t length,
                       const char *new_name, size_t new_length);

#define AFP_TOKEN_MAX   64   ///< A session token, at most, in bytes.
#define AFP_MESSAGE_MAX 255  ///< A server's message, at most, in bytes.

    /** FPGetUserInfo of the user logged on (ThisUser): @p user_id gets the user's ID. */
    int32_t afp_get_user_info(afp_client *client, uint32_t *user_id);

    /**
     * FPGetSessionToken with kLoginWithTimeAndID: @p id (@p id_length bytes) is the client's own for this session,
     * @p time the client's boot; @p token gets the server's token, at most AFP_TOKEN_MAX bytes, and @p token_length
     * its length.
     */
    int32_t afp_get_session_token(afp_client *client, const uint8_t *id, size_t id_length, uint32_t time,
                                  uint8_t *token, size_t *token_length);

    /** FPDisconnectOldSession: the session of @p token hands its open forks and locks to this one. */
    int32_t afp_disconnect_old_session(afp_client *client, const uint8_t *token, size_t token_length);

    /**
     * FPGetSrvrMsg of the server's message (@p server) or the logon message: UTF-8 on AFP 3, else in the server's
     * Macintosh encoding, into @p out of @p size bytes, terminated.
     */
    int32_t afp_get_srvr_msg(afp_client *client, bool server, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_AFP_AFPCALL_H