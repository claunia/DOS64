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
 * @file rpcbind.c
 * @brief The portmapper's GETPORT and rpcbind's GETADDR (RFC 1833).
 */

#include "rpcbind.h"
#include <base/string.h>

oncrpc_status rpcbind_getport(oncrpc_client *client, uint32_t program, uint32_t version, uint16_t *port)
{
    xdr_writer w;
    xdr_reader r;

    *port = 0;

    // struct mapping: the program, its version, the protocol, and a port the call does not use.
    oncrpc_begin(client, &w, RPCBIND_PROGRAM, 2, PMAPPROC_GETPORT);
    xdr_put_u32(&w, program);
    xdr_put_u32(&w, version);
    xdr_put_u32(&w, RPCBIND_IPPROTO_TCP);
    xdr_put_u32(&w, 0);

    oncrpc_status status = oncrpc_call(client, &w, &r);

    if(status != ONCRPC_OK) return status;

    uint32_t value = xdr_get_u32(&r);

    if(r.failed || value > 0xFFFF) return ONCRPC_E_BAD_REPLY;

    *port = (uint16_t)value;
    return ONCRPC_OK;
}

bool rpcbind_uaddr_port(const char *uaddr, uint16_t *port)
{
    size_t   length = base_strlen(uaddr);
    uint32_t parts[2];

    // The last two numbers, from the end.
    for(int i = 1; i >= 0; i--)
    {
        uint32_t value = 0, scale = 1;
        size_t   digits = 0;

        while(length && uaddr[length - 1] >= '0' && uaddr[length - 1] <= '9' && digits < 3)
        {
            value += (uint32_t)(uaddr[--length] - '0') * scale;
            scale *= 10;
            digits++;
        }

        if(!digits || value > 255 || !length || uaddr[length - 1] != '.') return false;

        length--;
        parts[i] = value;
    }

    // Something must come before them: the host's address.
    if(!length) return false;

    *port = (uint16_t)(parts[0] << 8 | parts[1]);
    return true;
}

oncrpc_status rpcbind_getaddr(oncrpc_client *client, uint32_t rpcbind_version, uint32_t program, uint32_t version,
                              char *uaddr, size_t size, uint16_t *port)
{
    xdr_writer w;
    xdr_reader r;

    *port = 0;

    if(size) uaddr[0] = '\0';

    // struct rpcb: the program, its version, the netid, and an address and an owner the call does not use.
    oncrpc_begin(client, &w, RPCBIND_PROGRAM, rpcbind_version, RPCBPROC_GETADDR);
    xdr_put_u32(&w, program);
    xdr_put_u32(&w, version);
    xdr_put_string(&w, "tcp");
    xdr_put_string(&w, "");
    xdr_put_string(&w, "");

    oncrpc_status status = oncrpc_call(client, &w, &r);

    if(status != ONCRPC_OK) return status;

    xdr_get_string(&r, uaddr, size);

    if(r.failed) return ONCRPC_E_BAD_REPLY;

    // An empty address is a program not registered; one without a port, of no use.
    if(uaddr[0] && !rpcbind_uaddr_port(uaddr, port)) *port = 0;

    return ONCRPC_OK;
}

oncrpc_status rpcbind_find_port(oncrpc_client *client, uint32_t program, uint32_t version, uint16_t *port)
{
    oncrpc_status status = rpcbind_getport(client, program, version, port);

    if(status != ONCRPC_E_PROG_MISMATCH) return status;

    char uaddr[RPCBIND_UADDR_MAX];

    status = rpcbind_getaddr(client, 4, program, version, uaddr, sizeof(uaddr), port);

    if(status == ONCRPC_E_PROG_MISMATCH)
        status = rpcbind_getaddr(client, 3, program, version, uaddr, sizeof(uaddr), port);

    return status;
}