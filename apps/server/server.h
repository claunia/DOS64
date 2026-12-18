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
 * @file server.h
 * @brief SERVER.EXE's state: its configuration, the clients' connections, sessions, trees and open files.
 */

#ifndef DOS64_SERVER_SERVER_H
#define DOS64_SERVER_SERVER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <smb/wire.h>

#include "auth.h"
#include "rpc.h"

#define SERVER_SHARES      32
#define SERVER_ACCOUNTS    32
#define SERVER_CONNECTIONS 8
#define SERVER_SESSIONS    4   ///< Per connection.
#define SERVER_TREES       8   ///< Per session.
#define SERVER_OPENS       64  ///< Per connection.
#define SERVER_NAME_MAX    64
#define SERVER_PATH_MAX    1024
#define SERVER_IO_MAX      65536                   ///< The most a READ or WRITE moves.
#define SERVER_FRAME_MAX   (SERVER_IO_MAX + 4096)  ///< The largest message taken.
#define SERVER_OUT_MAX     (2 * SERVER_FRAME_MAX)  ///< What waits to go to a client, at most.

typedef struct
{
    char name[SERVER_NAME_MAX];  ///< As clients ask for it; IPC$ is the pipe share.
    char path[SERVER_PATH_MAX];  ///< The directory, "C:\\DOCS", without a final separator.
    char remark[128];
    bool encrypt;  ///< Its traffic must be encrypted.
} server_share;

typedef struct
{
    char    name[SERVER_NAME_MAX];
    uint8_t hash[16];  ///< The NT hash of its password.
} server_account;

/** What SERVER.INI says. */
typedef struct
{
    char           name[16];  ///< The server's NetBIOS name.
    char           workgroup[16];
    uint16_t       port;
    bool           encrypt;  ///< Every session's traffic must be encrypted.
    server_share   shares[SERVER_SHARES];
    unsigned       share_count;
    server_account accounts[SERVER_ACCOUNTS];
    unsigned       account_count;
} server_config;

/**
 * Reads SERVER.INI's text, @p length bytes, into @p config, which starts with the defaults: false with the number
 * of the line it does not understand in *@p bad_line.
 */
bool server_config_parse(const char *text, size_t length, server_config *config, unsigned *bad_line);

/**
 * Writes to @p out SERVER.INI's text @p text with @p key of @p section set to @p value, or removed when @p value is
 * NULL. A key found keeps its line's place; a new one goes after the section's last key, or in a new section at the
 * end. Comments and the other lines stay as they were. The new length, or 0 when @p size is too small.
 */
size_t server_ini_set(const char *text, size_t length, const char *section, const char *key, const char *value,
                      char *out, size_t size);

/** The share @p name names, case aside, or NULL. */
const server_share *server_config_share(const server_config *config, const char *name);

/** The account @p name names, case aside, or NULL. */
const server_account *server_config_account(const server_config *config, const char *name);

/// Connections.

typedef struct
{
    uint32_t id;       ///< 0 when free.
    int      share;    ///< Its index in the configuration, or -1 for IPC$.
    bool     encrypt;  ///< Its requests must come encrypted.
} server_tree;

typedef struct
{
    uint64_t    id;     ///< 0 when free.
    bool        valid;  ///< Logged on; before, in the middle of the logon.
    auth_state  auth;
    uint8_t     signing_key[16];
    bool        encrypt;             ///< Its requests must come encrypted.
    uint8_t     encryption_key[16];  ///< For what the server sends.
    uint8_t     decryption_key[16];  ///< For what the client sends.
    uint8_t     preauth[64];         ///< SMB 3.1.1's hash of the logon's messages.
    server_tree trees[SERVER_TREES];
} server_session;

typedef struct
{
    uint64_t  id;  ///< 0 when free: both halves of the FileId.
    uint64_t  session;
    uint32_t  tree;
    int64_t   handle;  ///< DOS64's, for a file; -1 for a directory.
    bool      directory, writable, delete_on_close;
    char      path[SERVER_PATH_MAX];  ///< DOS64's path.
    char      name[SERVER_PATH_MAX];  ///< As the client named it, from the share's root.
    int64_t   search;                 ///< QUERY_DIRECTORY's DOS64 search, or -1.
    unsigned  search_next;            ///< Entries given: "." and ".." are 0 and 1.
    bool      search_done;
    bool      has_pending;    ///< An entry found that did not fit in the last answer.
    uint8_t   pending[1024];  ///< That entry, a dos64_find_data.
    bool      pipe;           ///< IPC$'s srvsvc rather than a file.
    rpc_state rpc;
    uint8_t  *pipe_out;  ///< What the pipe answered, for READ to take.
    size_t    pipe_length, pipe_at;
    char      pattern[SERVER_NAME_MAX * 4];
} server_open;

typedef struct
{
    int64_t        socket;  ///< -1 when free.
    uint8_t       *in;      ///< What came, up to a whole frame.
    size_t         in_length;
    uint8_t       *out;  ///< What waits to go.
    size_t         out_length, out_sent;
    uint16_t       dialect;       ///< 0 before NEGOTIATE.
    uint16_t       cipher;        ///< SMB2_CIPHER_*, or 0 without encryption.
    uint32_t       capabilities;  ///< The server's, as NEGOTIATE gave them.
    uint32_t       client_capabilities;
    uint16_t       client_security;
    uint8_t        client_guid[16];
    uint16_t       client_dialects[16];
    unsigned       client_dialect_count;
    uint8_t        preauth[64];  ///< SMB 3.1.1's hash of NEGOTIATE.
    server_session sessions[SERVER_SESSIONS];
    server_open    opens[SERVER_OPENS];
    uint32_t       next_tree;
    bool           broken;  ///< A message that should not have come: the connection ends.
} server_connection;

/** The server's state, for the protocol's handlers. */
typedef struct
{
    server_config     config;
    uint8_t           guid[16];
    uint64_t          start_time;  ///< FILETIME.
    int64_t           random;      ///< RANDOM$'s handle.
    uint64_t          next_id;
    server_connection connections[SERVER_CONNECTIONS];
    char              ini_path[64];  ///< Where SERVER.INI is, to save it.
} server_state;

extern server_state server;

/** Random bytes, from RANDOM$. */
void server_random(void *out, size_t length);

/** Handles the whole frame in @p c->in, a message without its four-byte length, queuing the answer in @p c->out. */
void server_message(server_connection *c, uint8_t *message, size_t length);

/** Share @p index is gone: its trees are disconnected, their files closed, and later shares' indices move down. */
void server_share_removed(int index);

/** Account @p name is gone: the sessions it logged on end, with their files. */
void server_user_removed(const char *name);

/** Frees a connection's sessions and open files. */
void server_connection_reset(server_connection *c);

/// files.c: DOS64's files as SMB2 sees them.

/** A file as SMB2 describes it. */
typedef struct
{
    uint64_t created, accessed, written, changed;  ///< FILETIMEs.
    uint64_t size, allocation;
    uint32_t attributes;  ///< Windows' FILE_ATTRIBUTE_*.
} files_info;

/** The current time, as a FILETIME. */
uint64_t files_now(void);

/** A DOS64 time as a FILETIME; DOS64's times have no time zone, and are taken as UTC. 0 when unknown. */
uint64_t files_filetime(const void *dos64_time);

/** A FILETIME as a DOS64 time. */
void files_from_filetime(uint64_t filetime, void *dos64_time);

/** DOS attributes as Windows'. */
uint32_t files_attributes(uint8_t dos);

/** A DOS64 file information as SMB2's. */
void files_info_of(const void *dos64_file_info, files_info *info);

/**
 * The DOS64 path of @p name (UTF-8, from the share's root, '\\' or '/' between its parts) in the share at
 * @p root: false when it climbs out of the share (".."), names a stream (':') or has wildcards.
 */
bool files_path(const char *root, const char *name, char *out, size_t size);

#endif  // DOS64_SERVER_SERVER_H