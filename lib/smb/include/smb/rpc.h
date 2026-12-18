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
 * @file rpc.h
 * @brief DCE/RPC over SMB2 named pipes (C706, MS-RPCE), and the server service calls NET VIEW needs (MS-SRVS).
 *
 * A pipe on a server's IPC$ share is bound to an interface, then called: each call writes a request and reads the
 * response's fragments, without authentication, as the session's logon covers the pipe. Requests and responses are
 * built and read by functions of their own, which the tests check.
 */

#ifndef DOS64_SMB_RPC_H
#define DOS64_SMB_RPC_H

#include <smb/smb2.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SMB_STATUS_INVALID_NETWORK_RESPONSE 0xC00000C3u  ///< A response that breaks the protocol.
#define SMB_STATUS_BUFFER_TOO_SMALL         0xC0000023u
#define SMB_STATUS_RPC_BIND_REFUSED         0xC0020052u  ///< RPC_NT_UNSUPPORTED_TYPE: the server refused the interface.

#define SMB_RPC_FRAGMENT 4280  ///< The fragments both sides send, at most: Windows' own size.

    /** An interface: its UUID, in its text's order, and its version. */
    typedef struct
    {
        uint8_t  uuid[16];
        uint16_t major, minor;
    } smb_rpc_interface;

    /** SRVSVC 3.0, the server service. */
    extern const smb_rpc_interface smb_rpc_srvsvc;

    /** A bound pipe. */
    typedef struct
    {
        smb_client *client;
        uint32_t    tree;
        smb_fid     fid;
        uint32_t    call_id;
    } smb_rpc_pipe;

    /** Opens the pipe @p name ("srvsvc") on @p tree, IPC$'s, and binds it to @p interface. */
    smb_status smb_rpc_open(smb_client *client, uint32_t tree, const char *name, const smb_rpc_interface *interface,
                            smb_rpc_pipe *pipe);

    /**
     * Calls operation @p opnum with the NDR @p stub, and gathers the response's stub, from every fragment, into
     * @p response, @p size bytes: its length in @p length. SMB_STATUS_BUFFER_TOO_SMALL when it does not fit; a fault
     * is its status.
     */
    smb_status smb_rpc_call(smb_rpc_pipe *pipe, uint16_t opnum, const void *stub, size_t stub_length, uint8_t *response,
                            size_t size, size_t *length);

    void smb_rpc_close(smb_rpc_pipe *pipe);

    /// Share types, as NetrShareEnum gives them.
#define SMB_SHARE_DISK    0
#define SMB_SHARE_PRINTER 1
#define SMB_SHARE_DEVICE  2
#define SMB_SHARE_IPC     3
#define SMB_SHARE_SPECIAL 0x80000000u  ///< Added to the type of the administrative shares, such as C$.

    /** Called with each share; false stops the listing. */
    typedef bool (*smb_share_visitor)(void *context, const char *name, uint32_t type, const char *remark);

    /**
     * Lists the shares of the server @p server ("NAME", without backslashes) the client is connected to, through
     * SRVSVC's NetrShareEnum at level 1, with @p buffer, @p size bytes, for the request and the response.
     */
    smb_status smb_share_enum(smb_client *client, const char *server, uint8_t *buffer, size_t size,
                              smb_share_visitor visit, void *context);

    /// The PDUs and stubs, for the tests.

    /** A bind PDU for @p interface with the NDR transfer syntax: its length, or 0 if @p size is too small. */
    size_t smb_rpc_bind_pdu(uint8_t *out, size_t size, uint32_t call_id, const smb_rpc_interface *interface);

    /** Whether @p pdu is a bind_ack that accepts the interface. */
    bool smb_rpc_bind_accepted(const uint8_t *pdu, size_t length);

    /** A request PDU, in one fragment: its length, or 0 if @p size is too small. */
    size_t smb_rpc_request_pdu(uint8_t *out, size_t size, uint32_t call_id, uint16_t opnum, const void *stub,
                               size_t length);

    /** NetrShareEnum's request stub, level 1, for @p server: its length, or 0 if @p size is too small. */
    size_t smb_srvsvc_share_enum_request(const char *server, uint8_t *out, size_t size);

    /**
     * Reads NetrShareEnum's response stub, giving each share to @p visit. Its WERROR is SMB_STATUS_ACCESS_DENIED when
     * 5, and SMB_STATUS_NOT_SUPPORTED when another than 0.
     */
    smb_status smb_srvsvc_share_enum_response(const uint8_t *stub, size_t length, smb_share_visitor visit,
                                              void *context);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SMB_RPC_H