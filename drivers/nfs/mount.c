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
 * @file mount.c
 * @brief MOUNT version 3's MNT, UMNT and EXPORT (RFC 1813's appendix I).
 */

#include "mount.h"
#include <base/string.h>

#define BAD_REPLY (NFS3_E_RPC + ONCRPC_E_BAD_REPLY)

static void begin(oncrpc_client *client, xdr_writer *w, uint32_t procedure)
{ oncrpc_begin(client, w, MOUNT_PROGRAM, MOUNT_VERSION, procedure); }

uint32_t mount_null(oncrpc_client *client)
{
    xdr_writer w;
    xdr_reader r;

    begin(client, &w, MOUNTPROC3_NULL);

    oncrpc_status status = oncrpc_call(client, &w, &r);

    return status == ONCRPC_OK ? NFS3_OK : NFS3_E_RPC + status;
}

uint32_t mount_mnt(oncrpc_client *client, const char *path, mount_result *result)
{
    xdr_writer w;
    xdr_reader r;

    base_memset(result, 0, sizeof(*result));
    begin(client, &w, MOUNTPROC3_MNT);
    xdr_put_string(&w, path);

    oncrpc_status rpc = oncrpc_call(client, &w, &r);

    if(rpc != ONCRPC_OK) return NFS3_E_RPC + rpc;

    uint32_t status = xdr_get_u32(&r);

    if(r.failed) return BAD_REPLY;

    if(status != NFS3_OK) return status;

    nfs3_get_fh(&r, &result->root);

    uint32_t count = xdr_get_u32(&r);

    // The flavours beyond those kept are read and passed over.
    for(uint32_t i = 0; i < count && !r.failed; i++)
    {
        uint32_t flavor = xdr_get_u32(&r);

        if(result->flavor_count < MOUNT_FLAVORS) result->flavors[result->flavor_count++] = flavor;
    }

    return r.failed ? BAD_REPLY : NFS3_OK;
}

uint32_t mount_umnt(oncrpc_client *client, const char *path)
{
    xdr_writer w;
    xdr_reader r;

    begin(client, &w, MOUNTPROC3_UMNT);
    xdr_put_string(&w, path);

    oncrpc_status status = oncrpc_call(client, &w, &r);

    return status == ONCRPC_OK ? NFS3_OK : NFS3_E_RPC + status;
}

uint32_t mount_export(oncrpc_client *client, mount_export_fn fn, void *context)
{
    xdr_writer w;
    xdr_reader r;

    begin(client, &w, MOUNTPROC3_EXPORT);

    oncrpc_status status = oncrpc_call(client, &w, &r);

    if(status != ONCRPC_OK) return NFS3_E_RPC + status;

    char path[MOUNT_PATH_MAX + 1];
    char groups[MOUNT_GROUPS_MAX];

    while(xdr_get_bool(&r))
    {
        xdr_get_string(&r, path, sizeof(path));
        groups[0] = '\0';

        while(xdr_get_bool(&r))
        {
            char name[MOUNT_NAME_MAX + 1];

            xdr_get_string(&r, name, sizeof(name));

            if(groups[0]) base_strlcat(groups, ",", sizeof(groups));

            base_strlcat(groups, name, sizeof(groups));
        }

        if(r.failed) return BAD_REPLY;

        if(!fn(context, path, groups)) return NFS3_OK;
    }

    return r.failed ? BAD_REPLY : NFS3_OK;
}

bool mount_takes_flavor(const mount_result *result, uint32_t flavor)
{
    if(!result->flavor_count) return flavor == ONCRPC_AUTH_NONE || flavor == ONCRPC_AUTH_SYS;

    for(uint32_t i = 0; i < result->flavor_count; i++)
        if(result->flavors[i] == flavor) return true;

    return false;
}