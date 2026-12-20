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
 * @file smb2.h
 * @brief An SMB client: SMB2 and SMB3 (MS-SMB2), and SMB1's NT LM 0.12 (MS-CIFS, MS-SMB) for servers that have
 * nothing newer; one connection to a server, its session and its trees, in blocking calls.
 */

#ifndef DOS64_SMB_SMB2_H
#define DOS64_SMB_SMB2_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <smb/wire.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SMB_MAX_IO   65536  ///< What one READ or WRITE moves, at most: one credit.
#define SMB_NAME_MAX 768    ///< A UTF-8 name, with its terminator.
#define SMB_PATH_MAX 1024

    /** How the client reaches the server: a TCP connection to its port 445, in practice. */
    typedef struct
    {
        /** Sends all of @p data: false when the connection failed. */
        bool (*send)(void *context, const void *data, size_t length);

        /** Receives exactly @p length bytes, waiting for them: false when the connection failed or timed out. */
        bool (*receive)(void *context, void *data, size_t length);

        /** Fills @p buffer with random bytes. */
        void (*random)(void *context, void *buffer, size_t length);

        /** The time now, as Windows' FILETIME: 100-ns units since 1601. */
        uint64_t (*filetime)(void *context);

        void *context;
    } smb_transport;

    typedef struct
    {
        uint64_t persistent, volatile_;
    } smb_fid;

    /** A file or directory, as CREATE, QUERY_INFO and QUERY_DIRECTORY describe it. */
    typedef struct
    {
        char     name[SMB_NAME_MAX];
        char     short_name[40];
        uint32_t attributes;
        uint64_t size;
        uint64_t created, accessed, written, changed;  ///< FILETIME; 0 when not known.
    } smb_file_info;

    /** Space on a share. */
    typedef struct
    {
        uint64_t total_units, free_units;
        uint32_t sectors_per_unit, bytes_per_sector;
        uint32_t serial;
        char     label[64];
    } smb_fs_info;

#define SMB_MESSAGE_MAX (SMB_MAX_IO + 4096)

#define SMB_DIALECT_NT1 0x0100  ///< SMB1's NT LM 0.12, as smb_client's dialect gives it.
#define SMB1_PATHS      32      ///< The SMB1 files whose paths are kept: the latest opened.

/// What a tree is, as SMB2's TREE_CONNECT gives its ShareType, for SMB1's service too.
#define SMB_TREE_DISK  1
#define SMB_TREE_PIPE  2
#define SMB_TREE_PRINT 3

    /** An open SMB1 file's path: SMB1 lists a directory, and renames to another, by names, where SMB2 uses handles. */
    typedef struct
    {
        bool     used;
        uint16_t fid;
        uint32_t age;  ///< When it was kept: the oldest makes room.
        char     path[SMB_PATH_MAX];
    } smb1_path;

    typedef struct
    {
        const smb_transport *transport;
        uint64_t             message_id;
        uint64_t             session_id;
        uint16_t             dialect;
        uint32_t             max_read, max_write, max_transact;
        uint64_t             server_time;  ///< The server's clock at NEGOTIATE, as FILETIME.
        bool                 guest;
        bool                 connected;
        bool                 signing_required;    ///< The server signs and wants signed messages.
        bool                 signing;             ///< Requests are signed, and signed answers checked.
        uint8_t              ntlm_key[16];        ///< NTLM's session key, which SMB2 signs with and SMB 3 derives from.
        uint8_t              signing_key[16];     ///< SMB 3's AES-CMAC key.
        bool                 encrypting;          ///< SMB 3's messages go encrypted, in transform headers.
        bool                 has_keys;            ///< The session has encryption keys: not a guest's.
        uint8_t              encryption_key[16];  ///< SMB 3's AES-CCM keys: for what the client sends,
        uint8_t              decryption_key[16];  ///< and for what it receives.
        bool                 keyed;               ///< SMB 3.1.1's session has a signing key: not a guest's.
        uint16_t             cipher;              ///< SMB 3.1.1's: 1 AES-128-CCM, 2 AES-128-GCM; 3.0.x's is CCM.
        uint8_t              preauth[64];         ///< SMB 3.1.1's pre-authentication hash of the connection,
        uint8_t              session_preauth[64];  ///< and of the session's logon, the keys' context.
        uint64_t             nonce;                ///< The next encrypted message's nonce.
        uint8_t              client_guid[16];
        bool                 smb1;          ///< The server speaks SMB1 only: NT LM 0.12.
        uint16_t             uid, mid;      ///< SMB1's user and next multiplex ids.
        uint32_t             capabilities;  ///< SMB1's server capabilities.
        uint32_t             session_key;   ///< SMB1's, echoed in SESSION_SETUP.
        uint32_t             max_buffer;    ///< SMB1's largest message the server takes.
        bool                 extended;      ///< SMB1's server logs on through SPNEGO; else with its challenge.
        uint8_t              challenge[8];  ///< SMB1's server challenge, without extended security.
        uint8_t              mac_key[64];   ///< SMB1's signing key: NTLM's session key, with the NTLMv2 response.
        size_t               mac_length;
        uint32_t             sequence;  ///< SMB1's next request's sequence number.
        smb1_path            paths[SMB1_PATHS];
        uint32_t             path_age;
        uint8_t              buffer[SMB_MESSAGE_MAX];  ///< The message being built or read.
        size_t               length;                   ///< Of the response in buffer, past its NetBIOS header.
    } smb_client;

    /**
     * Negotiates a dialect, and learns the server's limits and time: all NET TIME needs. SMB2 and SMB3 are preferred;
     * a server that speaks only SMB1 gets NT LM 0.12, and the client works the same through either.
     */
    smb_status smb_negotiate(smb_client *client, const smb_transport *transport);

    /**
     * Negotiates a dialect and logs on with NTLMv2 as @p user of @p domain; an empty user and password log on
     * anonymously, and a server may make any logon its guest's.
     */
    smb_status smb_connect(smb_client *client, const smb_transport *transport, const char *user, const char *domain,
                           const char *password, const char *workstation);

    /** Logs off. The transport is the caller's to close. */
    void smb_disconnect(smb_client *client);

    /** Connects to a disk share named "\\\\server\\share": its tree id. SMB_STATUS_BAD_NETWORK_NAME for another. */
    smb_status smb_tree_connect(smb_client *client, const char *unc, uint32_t *tree);
    /** Connects to a printer share, "\\\\server\\printer", for print jobs (D266); BAD_NETWORK_NAME for another. */
    smb_status smb_tree_connect_printer(smb_client *client, const char *unc, uint32_t *tree);
    /** Connects to a server's IPC$, "\\\\server\\IPC$", for its named pipes. */
    smb_status smb_tree_connect_ipc(smb_client *client, const char *unc, uint32_t *tree);
    void       smb_tree_disconnect(smb_client *client, uint32_t tree);

    /** Opens or creates @p path (relative to the share's root, "\\" between names; "" for the root). */
    smb_status smb_create(smb_client *client, uint32_t tree, const char *path, uint32_t access, uint32_t attributes,
                          uint32_t disposition, uint32_t options, smb_fid *fid, smb_file_info *info);
    /** Opens or creates @p path letting other opens do what @p share says (SMB_FILE_SHARE_*). */
    smb_status smb_create_shared(smb_client *client, uint32_t tree, const char *path, uint32_t access, uint32_t share,
                                 uint32_t attributes, uint32_t disposition, uint32_t options, smb_fid *fid,
                                 smb_file_info *info);
    smb_status smb_close(smb_client *client, uint32_t tree, smb_fid fid);

    /**
     * Locks @p length bytes of an open file from @p start, exclusively and without waiting, or unlocks a range locked
     * before when @p lock is false.
     */
    smb_status smb_lock(smb_client *client, uint32_t tree, smb_fid fid, uint64_t start, uint64_t length, bool lock);

    /** Reads up to SMB_MAX_IO bytes at @p offset: @p done is 0 at the end of the file. */
    smb_status smb_read(smb_client *client, uint32_t tree, smb_fid fid, uint64_t offset, void *buffer, size_t length,
                        size_t *done);
    smb_status smb_write(smb_client *client, uint32_t tree, smb_fid fid, uint64_t offset, const void *buffer,
                         size_t length, size_t *done);
    smb_status smb_flush(smb_client *client, uint32_t tree, smb_fid fid);

    /** Called with each directory entry; false stops the listing. */
    typedef bool (*smb_entry_visitor)(void *context, const smb_file_info *entry);

    /** Lists the open directory @p fid from its start, every entry matching @p pattern ("*" for all). */
    smb_status smb_list(smb_client *client, uint32_t tree, smb_fid fid, const char *pattern, smb_entry_visitor visit,
                        void *context);

    /** What an open file is: its size, attributes and times. */
    smb_status smb_query(smb_client *client, uint32_t tree, smb_fid fid, smb_file_info *info);

    /** Sets the times (0 leaves one) and attributes (0 leaves them) of an open file. */
    smb_status smb_set_basic(smb_client *client, uint32_t tree, smb_fid fid, uint64_t created, uint64_t accessed,
                             uint64_t written, uint32_t attributes);

    /** Sets an open file's size. */
    smb_status smb_set_size(smb_client *client, uint32_t tree, smb_fid fid, uint64_t size);

    /** Renames an open file to @p path, relative to the share's root. */
    smb_status smb_rename(smb_client *client, uint32_t tree, smb_fid fid, const char *path, bool replace);

    /** Marks an open file to go when it is closed. */
    smb_status smb_set_delete(smb_client *client, uint32_t tree, smb_fid fid);

    /** The share's size, free space and label, through an open file of it, such as its root. */
    smb_status smb_fs_query(smb_client *client, uint32_t tree, smb_fid fid, smb_fs_info *info);

    /** Converts FILETIME to seconds since 1970, and back. */
    int64_t  smb_filetime_to_unix(uint64_t filetime);
    uint64_t smb_unix_to_filetime(int64_t seconds);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SMB_SMB2_H