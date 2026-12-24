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
 * @file oncrpc.h
 * @brief ONC RPC version 2 over TCP (RFC 5531): calls, replies, record marking, AUTH_NONE and AUTH_SYS (D397).
 *
 * A client is a TCP connection's: its transport sends and receives bytes, as SMB.IFS's does, so that the tests feed it
 * recorded exchanges. A call is made in the client's buffer: oncrpc_begin() writes its header, with the client's
 * credential and a verifier of AUTH_NONE, and gives a writer for the procedure's arguments; oncrpc_call() sends it as
 * one record and reads records until the reply of its transaction id comes, which it checks, giving a reader at the
 * procedure's results. Replies of other transactions, which a call given up on may leave behind, are passed over.
 *
 * Record marking: each fragment is led by four bytes, its length in the low 31 bits and in the top one whether it is
 * the record's last. A call goes as one fragment; a reply may come in several, which are put together.
 */

#ifndef DOS64_NFS_ONCRPC_H
#define DOS64_NFS_ONCRPC_H

#include "xdr.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define ONCRPC_VERSION 2

#define ONCRPC_CALL  0
#define ONCRPC_REPLY 1

#define ONCRPC_MSG_ACCEPTED 0
#define ONCRPC_MSG_DENIED   1

/// accept_stat
#define ONCRPC_SUCCESS       0
#define ONCRPC_PROG_UNAVAIL  1
#define ONCRPC_PROG_MISMATCH 2
#define ONCRPC_PROC_UNAVAIL  3
#define ONCRPC_GARBAGE_ARGS  4
#define ONCRPC_SYSTEM_ERR    5

/// reject_stat
#define ONCRPC_RPC_MISMATCH 0
#define ONCRPC_AUTH_ERROR   1

/// auth_flavor
#define ONCRPC_AUTH_NONE  0
#define ONCRPC_AUTH_SYS   1
#define ONCRPC_AUTH_SHORT 2

#define ONCRPC_AUTH_BODY_MAX    400  ///< An opaque_auth's body, at most.
#define ONCRPC_MACHINE_NAME_MAX 255  ///< AUTH_SYS's machine name, at most.
#define ONCRPC_GROUPS_MAX       16   ///< AUTH_SYS's supplementary groups, at most.

#define ONCRPC_LAST_FRAGMENT 0x80000000u

    /** What a call came to. */
    typedef enum
    {
        ONCRPC_OK = 0,           ///< Accepted and carried out: the results follow.
        ONCRPC_E_TRANSPORT,      ///< The connection failed: sending or receiving.
        ONCRPC_E_TOO_LARGE,      ///< The call or its reply does not fit the client's buffers; the connection is lost.
        ONCRPC_E_BAD_REPLY,      ///< The reply breaks the protocol.
        ONCRPC_E_PROG_UNAVAIL,   ///< The server has no such program.
        ONCRPC_E_PROG_MISMATCH,  ///< Nor that version: the reply's low and high ones say which it has.
        ONCRPC_E_PROC_UNAVAIL,   ///< Nor that procedure.
        ONCRPC_E_GARBAGE_ARGS,   ///< It could not decode the arguments.
        ONCRPC_E_SYSTEM_ERR,     ///< It failed otherwise.
        ONCRPC_E_RPC_MISMATCH,   ///< It refused RPC version 2: low and high say which it takes.
        ONCRPC_E_AUTH_ERROR,     ///< It refused the credential: auth_stat says why.
    } oncrpc_status;

    /** The connection's bytes: each call sends or receives all of @p length, or fails. */
    typedef struct
    {
        bool (*send)(void *context, const void *data, size_t length);
        bool (*receive)(void *context, void *data, size_t length);
        void *context;
    } oncrpc_transport;

    /** A credential: AUTH_NONE, or AUTH_SYS's machine name, user, group and supplementary groups. */
    typedef struct
    {
        uint32_t flavor;  ///< ONCRPC_AUTH_NONE or ONCRPC_AUTH_SYS.
        uint32_t stamp;   ///< AUTH_SYS's stamp, any number the caller chooses.
        char     machine[ONCRPC_MACHINE_NAME_MAX + 1];
        uint32_t uid, gid;
        uint32_t groups[ONCRPC_GROUPS_MAX];
        uint32_t group_count;
    } oncrpc_cred;

    /** A connection's client. */
    typedef struct
    {
        const oncrpc_transport *transport;
        oncrpc_cred             cred;
        uint32_t                xid;   ///< The next call's transaction id.
        uint8_t                *send;  ///< The call's record, its first four bytes for its marker.
        size_t                  send_size;
        uint8_t                *receive;  ///< The reply's record, its fragments put together.
        size_t                  receive_size;
        size_t                  received;         ///< Bytes of the last reply.
        uint32_t                low, high;        ///< PROG_MISMATCH's and RPC_MISMATCH's versions.
        uint32_t                auth_stat;        ///< AUTH_ERROR's reason.
        uint32_t                verifier_flavor;  ///< The reply verifier's flavour, whose body is passed over.
    } oncrpc_client;

    /**
     * Sets up @p client on @p transport, with @p cred, its buffers @p send and @p receive given by the caller, and
     * @p xid its first transaction id (a random one, so that a new connection's replies are not taken for an old's).
     */
    void oncrpc_init(oncrpc_client *client, const oncrpc_transport *transport, const oncrpc_cred *cred, void *send,
                     size_t send_size, void *receive, size_t receive_size, uint32_t xid);

    /** Fills @p cred with AUTH_SYS's: false when @p machine is too long or there are too many groups. */
    bool oncrpc_cred_sys(oncrpc_cred *cred, uint32_t stamp, const char *machine, uint32_t uid, uint32_t gid,
                         const uint32_t *groups, uint32_t group_count);

    /** Writes an opaque_auth of @p cred: its flavour and body. */
    void oncrpc_put_cred(xdr_writer *w, const oncrpc_cred *cred);

    /** Writes a call's header for @p xid, before its arguments. */
    void oncrpc_put_call(xdr_writer *w, uint32_t xid, uint32_t program, uint32_t version, uint32_t procedure,
                         const oncrpc_cred *cred);

    /**
     * Reads a reply's header, before its results: ONCRPC_OK with @p r at them, or why it failed, with @p client's low,
     * high and auth_stat set. ONCRPC_E_BAD_REPLY for a message not a reply of @p xid.
     */
    oncrpc_status oncrpc_get_reply(oncrpc_client *client, xdr_reader *r, uint32_t xid);

    /** Starts a call in @p client's buffer: @p w is where its arguments go. */
    void oncrpc_begin(oncrpc_client *client, xdr_writer *w, uint32_t program, uint32_t version, uint32_t procedure);

    /**
     * Sends the call begun in @p w and waits for its reply: ONCRPC_OK with @p results at the procedure's results, or
     * why not. A transport's failure or a reply too large leaves the connection unusable.
     */
    oncrpc_status oncrpc_call(oncrpc_client *client, xdr_writer *w, xdr_reader *results);

    /**
     * Receives one record into @p buffer, of @p size bytes, its fragments put together: its length in @p length.
     * ONCRPC_E_TOO_LARGE when it does not fit, ONCRPC_E_TRANSPORT when the bytes do not come.
     */
    oncrpc_status oncrpc_receive_record(const oncrpc_transport *transport, void *buffer, size_t size, size_t *length);

    /** Sends @p length bytes as one record, in fragments of at most @p fragment bytes. */
    oncrpc_status oncrpc_send_record(const oncrpc_transport *transport, const void *data, size_t length,
                                     size_t fragment);

    /** A status's name, for the log. */
    const char *oncrpc_status_name(oncrpc_status status);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NFS_ONCRPC_H