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
 * @file nlm.c
 * @brief NLM version 4's TEST, LOCK, CANCEL, UNLOCK and FREE_ALL, and NSM's SM_NOTIFY (XNFS, version 3W).
 */

#include "nlm.h"
#include <base/string.h>
#include <dos64/ifs.h>

#define BAD_REPLY (NFS3_E_RPC + ONCRPC_E_BAD_REPLY)

/** Starts a call of NLM's @p procedure, with its cookie: the transaction id, four bytes, most significant first. */
static uint32_t begin(oncrpc_client *client, xdr_writer *w, uint32_t procedure)
{
    uint32_t cookie   = client->xid;
    uint8_t  bytes[4] = {(uint8_t)(cookie >> 24), (uint8_t)(cookie >> 16), (uint8_t)(cookie >> 8), (uint8_t)cookie};

    oncrpc_begin(client, w, NLM_PROGRAM, NLM_VERSION, procedure);
    xdr_put_opaque(w, bytes, sizeof(bytes));
    return cookie;
}

static void put_range(xdr_writer *w, const nlm_range *range)
{
    xdr_put_string(w, range->caller);
    nfs3_put_fh(w, range->fh);
    xdr_put_opaque(w, range->owner, range->owner_length);
    xdr_put_i32(w, range->svid);
    xdr_put_u64(w, range->offset);
    xdr_put_u64(w, range->length);
}

/** Sends the call and reads the reply's cookie, which must be @p cookie, and its nlm4_stats. */
static uint32_t call(oncrpc_client *client, xdr_writer *w, xdr_reader *r, uint32_t cookie)
{
    oncrpc_status status = oncrpc_call(client, w, r);

    if(status != ONCRPC_OK) return NFS3_E_RPC + status;

    size_t         length;
    const uint8_t *bytes = xdr_get_opaque(r, NLM_NETOBJ_MAX, &length);
    uint32_t       stat  = xdr_get_u32(r);

    if(r->failed || length != 4 ||
       ((uint32_t)bytes[0] << 24 | (uint32_t)bytes[1] << 16 | (uint32_t)bytes[2] << 8 | bytes[3]) != cookie)
        return BAD_REPLY;

    return stat;
}

uint32_t nlm_null(oncrpc_client *client)
{
    xdr_writer w;
    xdr_reader r;

    oncrpc_begin(client, &w, NLM_PROGRAM, NLM_VERSION, NLMPROC4_NULL);

    oncrpc_status status = oncrpc_call(client, &w, &r);

    return status == ONCRPC_OK ? NLM4_GRANTED : NFS3_E_RPC + status;
}

uint32_t nlm_test(oncrpc_client *client, const nlm_range *range, bool exclusive, nlm_holder *holder)
{
    xdr_writer w;
    xdr_reader r;

    base_memset(holder, 0, sizeof(*holder));

    uint32_t cookie = begin(client, &w, NLMPROC4_TEST);

    xdr_put_bool(&w, exclusive);
    put_range(&w, range);

    uint32_t status = call(client, &w, &r, cookie);

    if(status != NLM4_DENIED) return status;

    size_t         length;
    const uint8_t *owner;

    holder->exclusive    = xdr_get_bool(&r);
    holder->svid         = xdr_get_i32(&r);
    owner                = xdr_get_opaque(&r, NLM_NETOBJ_MAX, &length);
    holder->offset       = xdr_get_u64(&r);
    holder->length       = xdr_get_u64(&r);
    holder->owner_length = (uint32_t)length;

    if(r.failed) return BAD_REPLY;

    base_memcpy(holder->owner, owner, length < NLM_OWNER_MAX ? length : NLM_OWNER_MAX);
    return status;
}

/** LOCK and NM_LOCK: nlm4_lockargs. */
static uint32_t lock(oncrpc_client *client, uint32_t procedure, const nlm_range *range, bool exclusive, bool block,
                     bool reclaim, int32_t state)
{
    xdr_writer w;
    xdr_reader r;
    uint32_t   cookie = begin(client, &w, procedure);

    xdr_put_bool(&w, block);
    xdr_put_bool(&w, exclusive);
    put_range(&w, range);
    xdr_put_bool(&w, reclaim);
    xdr_put_i32(&w, state);
    return call(client, &w, &r, cookie);
}

uint32_t nlm_lock(oncrpc_client *client, const nlm_range *range, bool exclusive, bool block, bool reclaim,
                  int32_t state)
{ return lock(client, NLMPROC4_LOCK, range, exclusive, block, reclaim, state); }

uint32_t nlm_nm_lock(oncrpc_client *client, const nlm_range *range, bool exclusive, bool block, bool reclaim,
                     int32_t state)
{ return lock(client, NLMPROC4_NM_LOCK, range, exclusive, block, reclaim, state); }

uint32_t nlm_cancel(oncrpc_client *client, const nlm_range *range, bool exclusive, bool block)
{
    xdr_writer w;
    xdr_reader r;
    uint32_t   cookie = begin(client, &w, NLMPROC4_CANCEL);

    xdr_put_bool(&w, block);
    xdr_put_bool(&w, exclusive);
    put_range(&w, range);
    return call(client, &w, &r, cookie);
}

uint32_t nlm_unlock(oncrpc_client *client, const nlm_range *range)
{
    xdr_writer w;
    xdr_reader r;
    uint32_t   cookie = begin(client, &w, NLMPROC4_UNLOCK);

    put_range(&w, range);
    return call(client, &w, &r, cookie);
}

uint32_t nlm_free_all(oncrpc_client *client, const char *caller, int32_t state)
{
    xdr_writer w;
    xdr_reader r;

    // nlm4_notify, without a cookie, and no results.
    oncrpc_begin(client, &w, NLM_PROGRAM, NLM_VERSION, NLMPROC4_FREE_ALL);
    xdr_put_string(&w, caller);
    xdr_put_i32(&w, state);

    oncrpc_status status = oncrpc_call(client, &w, &r);

    return status == ONCRPC_OK ? NLM4_GRANTED : NFS3_E_RPC + status;
}

uint32_t nsm_notify(oncrpc_client *client, const char *caller, int32_t state)
{
    xdr_writer w;
    xdr_reader r;

    // stat_chge: the machine's name and its new state; no results.
    oncrpc_begin(client, &w, NSM_PROGRAM, NSM_VERSION, SM_NOTIFY);
    xdr_put_string(&w, caller);
    xdr_put_i32(&w, state);

    oncrpc_status status = oncrpc_call(client, &w, &r);

    return status == ONCRPC_OK ? NLM4_GRANTED : NFS3_E_RPC + status;
}

int nlm_error(uint32_t status)
{
    if(nfs3_is_rpc_error(status))
    {
        // A server without a lock manager: locks are not supported there (D397).
        switch((oncrpc_status)(status - NFS3_E_RPC))
        {
            case ONCRPC_OK:
                return 0;
            case ONCRPC_E_PROG_UNAVAIL:
            case ONCRPC_E_PROG_MISMATCH:
            case ONCRPC_E_PROC_UNAVAIL:
                return ERROR_NOT_SUPPORTED;
            default:
                return nfs3_error(status);
        }
    }

    switch(status)
    {
        case NLM4_GRANTED:
            return 0;
        case NLM4_DENIED:
        case NLM4_BLOCKED:
        case NLM4_DENIED_GRACE_PERIOD:
        case NLM4_DEADLCK:
            return ERROR_LOCK_VIOLATION;
        case NLM4_DENIED_NOLOCKS:
            return ERROR_SHARING_BUFFER_EXCEEDED;
        case NLM4_ROFS:
            return ERROR_WRITE_PROTECT;
        case NLM4_STALE_FH:
            return ERROR_INVALID_HANDLE;
        case NLM4_FBIG:
            return ERROR_INVALID_PARAMETER;
        default:  // NLM4_FAILED and what XNFS has not.
            return ERROR_GEN_FAILURE;
    }
}

const char *nlm_status_name(uint32_t status)
{
    static const char *const names[] = {
        "NLM4_GRANTED", "NLM4_DENIED", "NLM4_DENIED_NOLOCKS", "NLM4_BLOCKED", "NLM4_DENIED_GRACE_PERIOD",
        "NLM4_DEADLCK", "NLM4_ROFS",   "NLM4_STALE_FH",       "NLM4_FBIG",    "NLM4_FAILED"};

    if(nfs3_is_rpc_error(status)) return oncrpc_status_name((oncrpc_status)(status - NFS3_E_RPC));

    return status < sizeof(names) / sizeof(names[0]) ? names[status] : "unknown";
}