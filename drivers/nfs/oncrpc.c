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
 * @file oncrpc.c
 * @brief ONC RPC's calls and replies over TCP's record marking (RFC 5531).
 */

#include "oncrpc.h"
#include <base/string.h>

#define STALE_REPLIES 16  ///< Replies of other transactions passed over before a call gives up.

void oncrpc_init(oncrpc_client *client, const oncrpc_transport *transport, const oncrpc_cred *cred, void *send,
                 size_t send_size, void *receive, size_t receive_size, uint32_t xid)
{
    base_memset(client, 0, sizeof(*client));
    client->transport    = transport;
    client->cred         = *cred;
    client->xid          = xid;
    client->send         = send;
    client->send_size    = send_size;
    client->receive      = receive;
    client->receive_size = receive_size;
}

bool oncrpc_cred_sys(oncrpc_cred *cred, uint32_t stamp, const char *machine, uint32_t uid, uint32_t gid,
                     const uint32_t *groups, uint32_t group_count)
{
    if(base_strlen(machine) > ONCRPC_MACHINE_NAME_MAX || group_count > ONCRPC_GROUPS_MAX) return false;

    base_memset(cred, 0, sizeof(*cred));
    cred->flavor = ONCRPC_AUTH_SYS;
    cred->stamp  = stamp;
    base_strlcpy(cred->machine, machine, sizeof(cred->machine));
    cred->uid         = uid;
    cred->gid         = gid;
    cred->group_count = group_count;

    for(uint32_t i = 0; i < group_count; i++) cred->groups[i] = groups[i];

    return true;
}

void oncrpc_put_cred(xdr_writer *w, const oncrpc_cred *cred)
{
    if(cred->flavor != ONCRPC_AUTH_SYS)
    {
        xdr_put_u32(w, ONCRPC_AUTH_NONE);
        xdr_put_u32(w, 0);
        return;
    }

    // The body's length goes before it: written once the body is.
    xdr_put_u32(w, ONCRPC_AUTH_SYS);

    size_t length_at = w->at;

    xdr_put_u32(w, 0);

    size_t start = w->at;

    xdr_put_u32(w, cred->stamp);
    xdr_put_string(w, cred->machine);
    xdr_put_u32(w, cred->uid);
    xdr_put_u32(w, cred->gid);
    xdr_put_u32(w, cred->group_count);

    for(uint32_t i = 0; i < cred->group_count && i < ONCRPC_GROUPS_MAX; i++) xdr_put_u32(w, cred->groups[i]);

    if(w->failed) return;

    size_t length = w->at - start;

    w->data[length_at]     = (uint8_t)(length >> 24);
    w->data[length_at + 1] = (uint8_t)(length >> 16);
    w->data[length_at + 2] = (uint8_t)(length >> 8);
    w->data[length_at + 3] = (uint8_t)length;
}

void oncrpc_put_call(xdr_writer *w, uint32_t xid, uint32_t program, uint32_t version, uint32_t procedure,
                     const oncrpc_cred *cred)
{
    xdr_put_u32(w, xid);
    xdr_put_u32(w, ONCRPC_CALL);
    xdr_put_u32(w, ONCRPC_VERSION);
    xdr_put_u32(w, program);
    xdr_put_u32(w, version);
    xdr_put_u32(w, procedure);
    oncrpc_put_cred(w, cred);

    // The verifier: AUTH_NONE's, as AUTH_SYS has none.
    xdr_put_u32(w, ONCRPC_AUTH_NONE);
    xdr_put_u32(w, 0);
}

oncrpc_status oncrpc_get_reply(oncrpc_client *client, xdr_reader *r, uint32_t xid)
{
    client->low = client->high = client->auth_stat = 0;

    if(xdr_get_u32(r) != xid || xdr_get_u32(r) != ONCRPC_REPLY || r->failed) return ONCRPC_E_BAD_REPLY;

    oncrpc_status status;
    uint32_t      reply_stat = xdr_get_u32(r);

    if(reply_stat == ONCRPC_MSG_ACCEPTED)
    {
        size_t length;

        client->verifier_flavor = xdr_get_u32(r);
        xdr_get_opaque(r, ONCRPC_AUTH_BODY_MAX, &length);

        switch(xdr_get_u32(r))
        {
            case ONCRPC_SUCCESS:
                status = ONCRPC_OK;
                break;
            case ONCRPC_PROG_UNAVAIL:
                status = ONCRPC_E_PROG_UNAVAIL;
                break;
            case ONCRPC_PROG_MISMATCH:
                client->low  = xdr_get_u32(r);
                client->high = xdr_get_u32(r);
                status       = ONCRPC_E_PROG_MISMATCH;
                break;
            case ONCRPC_PROC_UNAVAIL:
                status = ONCRPC_E_PROC_UNAVAIL;
                break;
            case ONCRPC_GARBAGE_ARGS:
                status = ONCRPC_E_GARBAGE_ARGS;
                break;
            case ONCRPC_SYSTEM_ERR:
                status = ONCRPC_E_SYSTEM_ERR;
                break;
            default:
                status = ONCRPC_E_BAD_REPLY;
                break;
        }
    }
    else if(reply_stat == ONCRPC_MSG_DENIED)
    {
        switch(xdr_get_u32(r))
        {
            case ONCRPC_RPC_MISMATCH:
                client->low  = xdr_get_u32(r);
                client->high = xdr_get_u32(r);
                status       = ONCRPC_E_RPC_MISMATCH;
                break;
            case ONCRPC_AUTH_ERROR:
                client->auth_stat = xdr_get_u32(r);
                status            = ONCRPC_E_AUTH_ERROR;
                break;
            default:
                status = ONCRPC_E_BAD_REPLY;
                break;
        }
    }
    else
        status = ONCRPC_E_BAD_REPLY;

    return r->failed ? ONCRPC_E_BAD_REPLY : status;
}

oncrpc_status oncrpc_receive_record(const oncrpc_transport *transport, void *buffer, size_t size, size_t *length)
{
    uint8_t *to    = buffer;
    size_t   total = 0;

    *length = 0;

    for(;;)
    {
        uint8_t marker[4];

        if(!transport->receive(transport->context, marker, sizeof(marker))) return ONCRPC_E_TRANSPORT;

        uint32_t word = (uint32_t)marker[0] << 24 | (uint32_t)marker[1] << 16 | (uint32_t)marker[2] << 8 | marker[3];
        size_t   fragment = word & ~ONCRPC_LAST_FRAGMENT;

        if(fragment > size - total) return ONCRPC_E_TOO_LARGE;

        if(fragment && !transport->receive(transport->context, to + total, fragment)) return ONCRPC_E_TRANSPORT;

        total += fragment;

        if(word & ONCRPC_LAST_FRAGMENT) break;
    }

    *length = total;
    return ONCRPC_OK;
}

oncrpc_status oncrpc_send_record(const oncrpc_transport *transport, const void *data, size_t length, size_t fragment)
{
    const uint8_t *from = data;

    if(!fragment || fragment > ~ONCRPC_LAST_FRAGMENT) fragment = ~ONCRPC_LAST_FRAGMENT;

    do
    {
        size_t   part      = length < fragment ? length : fragment;
        uint32_t word      = (uint32_t)part | (part == length ? ONCRPC_LAST_FRAGMENT : 0);
        uint8_t  marker[4] = {(uint8_t)(word >> 24), (uint8_t)(word >> 16), (uint8_t)(word >> 8), (uint8_t)word};

        if(!transport->send(transport->context, marker, sizeof(marker)) ||
           (part && !transport->send(transport->context, from, part)))
            return ONCRPC_E_TRANSPORT;

        from += part;
        length -= part;
    } while(length);

    return ONCRPC_OK;
}

void oncrpc_begin(oncrpc_client *client, xdr_writer *w, uint32_t program, uint32_t version, uint32_t procedure)
{
    // The record's marker goes in the first four bytes, so that a call is sent at once.
    xdr_writer_init(w, client->send + 4, client->send_size > 4 ? client->send_size - 4 : 0);

    if(client->send_size <= 4) w->failed = true;

    oncrpc_put_call(w, client->xid, program, version, procedure, &client->cred);
}

oncrpc_status oncrpc_call(oncrpc_client *client, xdr_writer *w, xdr_reader *results)
{
    uint32_t xid = client->xid++;

    xdr_reader_init(results, NULL, 0);
    results->failed = true;

    if(w->failed || w->at > ~ONCRPC_LAST_FRAGMENT) return ONCRPC_E_TOO_LARGE;

    uint32_t word = (uint32_t)w->at | ONCRPC_LAST_FRAGMENT;

    client->send[0] = (uint8_t)(word >> 24);
    client->send[1] = (uint8_t)(word >> 16);
    client->send[2] = (uint8_t)(word >> 8);
    client->send[3] = (uint8_t)word;

    if(!client->transport->send(client->transport->context, client->send, w->at + 4)) return ONCRPC_E_TRANSPORT;

    for(int stale = 0; stale <= STALE_REPLIES; stale++)
    {
        oncrpc_status status =
            oncrpc_receive_record(client->transport, client->receive, client->receive_size, &client->received);

        if(status != ONCRPC_OK) return status;

        xdr_reader r;

        xdr_reader_init(&r, client->receive, client->received);

        // Another transaction's reply, left by a call given up on: passed over.
        if(client->received >= 4 && xdr_get_u32(&r) != xid) continue;

        xdr_reader_init(&r, client->receive, client->received);
        status = oncrpc_get_reply(client, &r, xid);

        if(status == ONCRPC_OK) *results = r;

        return status;
    }

    return ONCRPC_E_BAD_REPLY;
}

const char *oncrpc_status_name(oncrpc_status status)
{
    static const char *const names[] = {"success",
                                        "connection failed",
                                        "message too large",
                                        "bad reply",
                                        "program unavailable",
                                        "program version mismatch",
                                        "procedure unavailable",
                                        "garbage arguments",
                                        "system error",
                                        "RPC version mismatch",
                                        "authentication error"};

    return (unsigned)status < sizeof(names) / sizeof(names[0]) ? names[status] : "unknown";
}