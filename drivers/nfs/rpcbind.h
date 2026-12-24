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
 * @file rpcbind.h
 * @brief The portmapper and rpcbind (RFC 1833): the TCP port of a program's version on a server (D397).
 *
 * The portmapper's GETPORT (version 2) answers with a port; rpcbind's GETADDR (versions 3 and 4) with a universal
 * address, "h1.h2.h3.h4.p1.p2" for IPv4 or an IPv6 address followed by ".p1.p2", whose last two numbers are the port.
 * rpcbind_find_port() asks with version 2, and with 4 then 3 where a server has no version 2. Each is a call on a
 * client connected to the server's port 111; a program not registered gives port 0.
 */

#ifndef DOS64_NFS_RPCBIND_H
#define DOS64_NFS_RPCBIND_H

#include "oncrpc.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define RPCBIND_PROGRAM 100000
#define RPCBIND_PORT    111

#define PMAPPROC_NULL    0
#define PMAPPROC_GETPORT 3
#define RPCBPROC_GETADDR 3

#define RPCBIND_IPPROTO_TCP 6
#define RPCBIND_UADDR_MAX   64  ///< A universal address's text, at most: the longest IPv6 address and the port.

    /** The portmapper's GETPORT (version 2) of @p program's @p version on TCP: its port, 0 when not registered. */
    oncrpc_status rpcbind_getport(oncrpc_client *client, uint32_t program, uint32_t version, uint16_t *port);

    /**
     * rpcbind's GETADDR (@p rpcbind_version 3 or 4) of @p program's @p version on netid "tcp": its universal address
     * in @p uaddr (empty when not registered) and its port in @p port, 0 when not registered or not an address.
     */
    oncrpc_status rpcbind_getaddr(oncrpc_client *client, uint32_t rpcbind_version, uint32_t program, uint32_t version,
                                  char *uaddr, size_t size, uint16_t *port);

    /** GETPORT, or where the server has no version 2, GETADDR of version 4 then 3. */
    oncrpc_status rpcbind_find_port(oncrpc_client *client, uint32_t program, uint32_t version, uint16_t *port);

    /** The port of universal address @p uaddr: false when it does not end in ".p1.p2" of numbers up to 255. */
    bool rpcbind_uaddr_port(const char *uaddr, uint16_t *port);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NFS_RPCBIND_H