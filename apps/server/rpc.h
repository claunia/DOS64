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
 * @brief SERVER.EXE's named pipe srvsvc: DCE/RPC (C706, MS-RPCE) and the server service's calls (MS-SRVS).
 *
 * A client binds the pipe to SRVSVC 3.0 with NDR's transfer syntax, then calls NetrShareEnum (15, or
 * NetrShareEnumSticky, 36) to list the shares, NetrShareGetInfo (16) for one, and NetrServerGetInfo (21) for the
 * server, as NET VIEW, smbclient -L and Windows' Explorer do. Each PDU written to the pipe gives its answer, cut into
 * fragments the client takes, to be read back. Other interfaces and transfer syntaxes are refused at the bind, other
 * calls answered with a fault. There is no authentication of its own: the SMB session's logon covers the pipe.
 */

#ifndef DOS64_SERVER_RPC_H
#define DOS64_SERVER_RPC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RPC_FRAGMENT 4280  ///< The largest fragment sent, Windows' own size.

/** What SRVSVC answers about. */
typedef struct
{
    const char        *server;  ///< The server's name.
    const char        *comment;
    unsigned           count;  ///< Its shares, IPC$ left out: the calls add it.
    const char *const *names;
    const char *const *remarks;
} rpc_shares;

/** A pipe's state: whether and how it is bound. */
typedef struct
{
    bool     bound;
    uint16_t context;  ///< The presentation context bound to SRVSVC.
    uint16_t max_fragment;
} rpc_state;

/**
 * Handles one PDU, @p length bytes at @p pdu, written to the pipe, and writes its answer, fragments one after the
 * other, to @p out: their length, or 0 when the PDU is not understood or the answer does not fit in @p room.
 */
size_t rpc_handle(rpc_state *state, const rpc_shares *shares, const uint8_t *pdu, size_t length, uint8_t *out,
                  size_t room);

#endif  // DOS64_SERVER_RPC_H