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

#ifdef __cplusplus
extern "C"
{
#endif

    typedef uint32_t smb_status;  ///< An NTSTATUS.

#define SMB_STATUS_SUCCESS                  0x00000000u
#define SMB_STATUS_PENDING                  0x00000103u
#define SMB_STATUS_NO_MORE_FILES            0x80000006u
#define SMB_STATUS_INVALID_PARAMETER        0xC000000Du
#define SMB_STATUS_NO_SUCH_FILE             0xC000000Fu
#define SMB_STATUS_END_OF_FILE              0xC0000011u
#define SMB_STATUS_MORE_PROCESSING_REQUIRED 0xC0000016u
#define SMB_STATUS_ACCESS_DENIED            0xC0000022u
#define SMB_STATUS_OBJECT_NAME_INVALID      0xC0000033u
#define SMB_STATUS_OBJECT_NAME_NOT_FOUND    0xC0000034u
#define SMB_STATUS_OBJECT_NAME_COLLISION    0xC0000035u
#define SMB_STATUS_OBJECT_PATH_NOT_FOUND    0xC000003Au
#define SMB_STATUS_SHARING_VIOLATION        0xC0000043u
#define SMB_STATUS_DELETE_PENDING           0xC0000056u
#define SMB_STATUS_LOGON_FAILURE            0xC000006Du
#define SMB_STATUS_DISK_FULL                0xC000007Fu
#define SMB_STATUS_FILE_IS_A_DIRECTORY      0xC00000BAu
#define SMB_STATUS_NOT_SUPPORTED            0xC00000BBu
#define SMB_STATUS_BAD_NETWORK_NAME         0xC00000CCu
#define SMB_STATUS_DIRECTORY_NOT_EMPTY      0xC0000101u
#define SMB_STATUS_NOT_A_DIRECTORY          0xC0000103u
#define SMB_STATUS_NETWORK_NAME_DELETED     0xC00000C9u
#define SMB_STATUS_USER_SESSION_DELETED     0xC0000203u
#define SMB_STATUS_CONNECTION_FAILED        0xC000023Cu  ///< Also what the transport failing gives.

/// Windows' file attributes.
#define SMB_ATTR_READONLY  0x00000001u
#define SMB_ATTR_HIDDEN    0x00000002u
#define SMB_ATTR_SYSTEM    0x00000004u
#define SMB_ATTR_DIRECTORY 0x00000010u
#define SMB_ATTR_ARCHIVE   0x00000020u
#define SMB_ATTR_NORMAL    0x00000080u

/// CREATE's dispositions.
#define SMB_FILE_OPEN         1
#define SMB_FILE_CREATE       2
#define SMB_FILE_OPEN_IF      3
#define SMB_FILE_OVERWRITE_IF 5

/// CREATE's options.
#define SMB_FILE_DIRECTORY_FILE     0x00000001u
#define SMB_FILE_NON_DIRECTORY_FILE 0x00000040u
#define SMB_FILE_DELETE_ON_CLOSE    0x00001000u

/// Access masks.
#define SMB_ACCESS_READ       0x00120089u  ///< FILE_GENERIC_READ.
#define SMB_ACCESS_WRITE      0x00120116u  ///< FILE_GENERIC_WRITE.
#define SMB_ACCESS_DELETE     0x00010000u
#define SMB_ACCESS_ATTRIBUTES 0x00000180u  ///< FILE_READ_ATTRIBUTES and FILE_WRITE_ATTRIBUTES.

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
    /** Connects to a server's IPC$, "\\\\server\\IPC$", for its named pipes. */
    smb_status smb_tree_connect_ipc(smb_client *client, const char *unc, uint32_t *tree);
    void       smb_tree_disconnect(smb_client *client, uint32_t tree);

    /** Opens or creates @p path (relative to the share's root, "\\" between names; "" for the root). */
    smb_status smb_create(smb_client *client, uint32_t tree, const char *path, uint32_t access, uint32_t attributes,
                          uint32_t disposition, uint32_t options, smb_fid *fid, smb_file_info *info);
    smb_status smb_close(smb_client *client, uint32_t tree, smb_fid fid);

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