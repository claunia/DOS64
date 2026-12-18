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
 * @file rpc.c
 * @brief SERVER.EXE's named pipe srvsvc: DCE/RPC and the server service's calls.
 */

#include "rpc.h"

#include <smb/ntlm.h>
#include <string.h>

#define PTYPE_REQUEST           0
#define PTYPE_RESPONSE          2
#define PTYPE_FAULT             3
#define PTYPE_BIND              11
#define PTYPE_BIND_ACK          12
#define PTYPE_ALTER             14
#define PTYPE_ALTER_RESP        15
#define PFC_FIRST               0x01
#define PFC_LAST                0x02
#define PFC_OBJECT_UUID         0x80
#define HEADER                  16
#define REQUEST_HEADER          24
#define FAULT_OP_RANGE          0x1C010002u  ///< nca_s_op_rng_error: an operation the interface does not have.
#define FAULT_PROTOCOL          0x1C01000Bu  ///< nca_proto_error.
#define OPNUM_SHARE_ENUM        15
#define OPNUM_SHARE_ENUM_STICKY 36  ///< NetrShareEnumSticky: NetrShareEnum's parameters, as rpcclient calls it.
#define OPNUM_SHARE_INFO        16
#define OPNUM_SERVER_INFO       21
#define ERROR_ACCESS_DENIED     5
#define ERROR_INVALID_LEVEL     124
#define NERR_NET_NAME_NOT_FOUND 2310
#define STYPE_DISKTREE          0
#define STYPE_IPC_SPECIAL       0x80000003u
#define PLATFORM_ID_NT          500
#define SV_TYPE                 0x00000003u  ///< SV_TYPE_WORKSTATION and SV_TYPE_SERVER.

/** SRVSVC 3.0, and NDR 2.0, in their wire order. */
static const uint8_t srvsvc[20] = {0xC8, 0x4F, 0x32, 0x4B, 0x70, 0x16, 0xD3, 0x01, 0x12, 0x78,
                                   0x5A, 0x47, 0xBF, 0x6E, 0xE1, 0x88, 3,    0,    0,    0};
static const uint8_t ndr[20]    = {0x04, 0x5D, 0x88, 0x8A, 0xEB, 0x1C, 0xC9, 0x11, 0x9F, 0xE8,
                                   0x08, 0x00, 0x2B, 0x10, 0x48, 0x60, 2,    0,    0,    0};

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p) { return get16(p) | (uint32_t)get16(p + 2) << 16; }

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, (uint16_t)v);
    put16(p + 2, (uint16_t)(v >> 16));
}

/// NDR, little-endian, as the client asked for.

typedef struct
{
    uint8_t *p;
    size_t   length, room;
    bool     full;
    uint32_t referent;  ///< The next pointer's referent ID.
} writer;

static void w32(writer *w, uint32_t v)
{
    while(w->length % 4) w->length++;

    if(w->length + 4 > w->room)
    {
        w->full = true;
        return;
    }

    put32(w->p + w->length, v);
    w->length += 4;
}

/** A unique or full pointer's referent ID: not zero. */
static void w_pointer(writer *w) { w32(w, w->referent += 4); }

/** A conformant varying string, terminator included. */
static void w_string(writer *w, const char *text)
{
    uint8_t utf16[1024];
    size_t  n     = smb_utf16(text ? text : "", utf16, sizeof(utf16) - 2);
    size_t  units = n / 2 + 1;

    utf16[n]     = 0;
    utf16[n + 1] = 0;
    w32(w, (uint32_t)units);
    w32(w, 0);
    w32(w, (uint32_t)units);

    if(w->length + units * 2 > w->room)
    {
        w->full = true;
        return;
    }

    memcpy(w->p + w->length, utf16, units * 2);
    w->length += units * 2;
}

typedef struct
{
    const uint8_t *p;
    size_t         at, length;
    bool           bad;
} reader;

static uint32_t r32(reader *r)
{
    while(r->at % 4) r->at++;

    if(r->at + 4 > r->length)
    {
        r->bad = true;
        return 0;
    }

    uint32_t v = get32(r->p + r->at);

    r->at += 4;
    return v;
}

/** A conformant varying string, into @p out as UTF-8. */
static void r_string(reader *r, char *out, size_t size)
{
    r32(r);
    r32(r);

    size_t units = r32(r);

    out[0] = '\0';

    if(r->bad || units > (r->length - r->at) / 2)
    {
        r->bad = true;
        return;
    }

    // Without its terminator.
    size_t bytes = units * 2;

    while(bytes >= 2 && !r->p[r->at + bytes - 2] && !r->p[r->at + bytes - 1]) bytes -= 2;

    if(!smb_utf8(r->p + r->at, bytes, out, size)) r->bad = true;

    r->at += units * 2;
}

/** A unique pointer to a string: skipped. */
static void r_unique_string(reader *r)
{
    char ignored[256];

    if(r32(r)) r_string(r, ignored, sizeof(ignored));
}

/// SRVSVC's calls: their response stubs.

static const char *remark_of(const rpc_shares *s, unsigned i) { return s->remarks[i] ? s->remarks[i] : ""; }

/** SHARE_INFO_0 or SHARE_INFO_1 of the share @p i, IPC$ being the last: the fixed part. */
static void share_fixed(writer *w, const rpc_shares *s, unsigned i, uint32_t level)
{
    w_pointer(w);

    if(level == 1)
    {
        w32(w, i < s->count ? STYPE_DISKTREE : STYPE_IPC_SPECIAL);
        w_pointer(w);
    }
}

/** And its strings, deferred. */
static void share_strings(writer *w, const rpc_shares *s, unsigned i, uint32_t level)
{
    w_string(w, i < s->count ? s->names[i] : "IPC$");

    if(level == 1) w_string(w, i < s->count ? remark_of(s, i) : "Remote IPC");
}

static void share_enum(reader *r, const rpc_shares *s, writer *w)
{
    r_unique_string(r);

    uint32_t level = r32(r);

    if(r->bad) return;

    unsigned total = s->count + 1;

    w32(w, level);
    w32(w, level);

    if(level != 0 && level != 1)
    {
        // A level DOS64's shares have nothing for, such as the administrators' 2 and 502.
        w32(w, 0);
        w32(w, 0);
        w32(w, 0);
        w32(w, level == 2 || level == 502 ? ERROR_ACCESS_DENIED : ERROR_INVALID_LEVEL);
        return;
    }

    // The container: its count and a pointer to the array, then the array and its strings.
    w_pointer(w);
    w32(w, total);
    w_pointer(w);
    w32(w, total);

    for(unsigned i = 0; i < total; i++) share_fixed(w, s, i, level);

    for(unsigned i = 0; i < total; i++) share_strings(w, s, i, level);

    w32(w, total);
    w32(w, 0);  // No resume handle: everything is in one answer.
    w32(w, 0);
}

static void share_info(reader *r, const rpc_shares *s, writer *w)
{
    char name[256];

    r_unique_string(r);
    r_string(r, name, sizeof(name));

    uint32_t level = r32(r);

    if(r->bad) return;

    unsigned found = s->count + 1;

    if(!strcmp(name, "IPC$") || !strcmp(name, "ipc$"))
        found = s->count;
    else
        for(unsigned i = 0; i < s->count; i++)
        {
            const char *a = name, *b = s->names[i];

            for(; *a && (*a | 0x20) == (*b | 0x20); a++, b++);

            if(!*a && !*b) found = i;
        }

    w32(w, level);

    if(found > s->count || (level != 0 && level != 1 && level != 1005))
    {
        w32(w, 0);
        w32(w, found > s->count ? NERR_NET_NAME_NOT_FOUND : ERROR_INVALID_LEVEL);
        return;
    }

    w_pointer(w);

    if(level == 1005)
        w32(w, 0);  // shi1005_flags: no caching policy, no DFS.
    else
    {
        share_fixed(w, s, found, level);
        share_strings(w, s, found, level);
    }

    w32(w, 0);
}

static void server_info(reader *r, const rpc_shares *s, writer *w)
{
    r_unique_string(r);

    uint32_t level = r32(r);

    if(r->bad) return;

    w32(w, level);

    if(level != 100 && level != 101)
    {
        w32(w, 0);
        w32(w, ERROR_INVALID_LEVEL);
        return;
    }

    w_pointer(w);
    w32(w, PLATFORM_ID_NT);
    w_pointer(w);

    if(level == 101)
    {
        w32(w, 10);
        w32(w, 0);
        w32(w, SV_TYPE);
        w_pointer(w);
    }

    w_string(w, s->server);

    if(level == 101) w_string(w, s->comment);

    w32(w, 0);
}

/// PDUs.

static void header(uint8_t *out, uint8_t type, uint8_t flags, uint16_t length, uint32_t call)
{
    out[0] = 5;
    out[1] = 0;
    out[2] = type;
    out[3] = flags;
    put32(out + 4, 0x00000010u);
    put16(out + 8, length);
    put16(out + 10, 0);
    put32(out + 12, call);
}

static size_t bind(rpc_state *state, const uint8_t *pdu, size_t length, uint8_t *out, size_t room)
{
    if(length < HEADER + 12) return 0;

    uint16_t client_fragment = get16(pdu + HEADER + 2);
    unsigned contexts        = pdu[HEADER + 8];
    size_t   at              = HEADER + 12, n;

    state->max_fragment = client_fragment < RPC_FRAGMENT ? client_fragment : RPC_FRAGMENT;

    if(state->max_fragment < 1024) state->max_fragment = 1024;

    // max_xmit_frag, max_recv_frag, assoc_group_id, the secondary address, then a result for each context.
    static const char address[] = "\\PIPE\\srvsvc";

    n = HEADER + 10 + sizeof(address);

    while(n % 4) n++;

    if(n + 4 + 24 * (size_t)contexts > room) return 0;

    memset(out, 0, n + 4 + 24 * (size_t)contexts);
    put16(out + HEADER, RPC_FRAGMENT);
    put16(out + HEADER + 2, RPC_FRAGMENT);
    put32(out + HEADER + 4, 0x00012345u);
    put16(out + HEADER + 8, sizeof(address));
    memcpy(out + HEADER + 10, address, sizeof(address));
    out[n] = (uint8_t)contexts;
    n += 4;

    for(unsigned i = 0; i < contexts; i++)
    {
        if(at + 24 > length) return 0;

        uint16_t id        = get16(pdu + at);
        unsigned syntaxes  = pdu[at + 2];
        bool     interface = !memcmp(pdu + at + 4, srvsvc, 20), with_ndr = false;

        if(at + 24 + 20 * (size_t)syntaxes > length) return 0;

        for(unsigned t = 0; t < syntaxes; t++)
            if(!memcmp(pdu + at + 24 + 20 * t, ndr, 20)) with_ndr = true;

        // Accepted, with NDR; or refused, as provider_rejection for an abstract (1) or transfer syntax (2).
        if(interface && with_ndr && !state->bound)
        {
            state->bound   = true;
            state->context = id;
            memcpy(out + n + 4, ndr, 20);
        }
        else
        {
            put16(out + n, 2);
            put16(out + n + 2, interface ? 2 : 1);
        }

        n += 24;
        at += 24 + 20 * (size_t)syntaxes;
    }

    header(out, pdu[2] == PTYPE_BIND ? PTYPE_BIND_ACK : PTYPE_ALTER_RESP, PFC_FIRST | PFC_LAST, (uint16_t)n,
           get32(pdu + 12));
    return n;
}

static size_t fault(const uint8_t *pdu, uint32_t status, uint8_t *out, size_t room)
{
    if(room < 32) return 0;

    memset(out, 0, 32);
    header(out, PTYPE_FAULT, PFC_FIRST | PFC_LAST, 32, get32(pdu + 12));
    put16(out + 20, get16(pdu + 20));
    put32(out + 24, status);
    return 32;
}

size_t rpc_handle(rpc_state *state, const rpc_shares *shares, const uint8_t *pdu, size_t length, uint8_t *out,
                  size_t room)
{
    // Version 5.0, little-endian, one whole PDU.
    if(length < HEADER || pdu[0] != 5 || pdu[1] != 0 || !(pdu[4] & 0x10) || get16(pdu + 8) != length) return 0;

    if(pdu[2] == PTYPE_BIND || pdu[2] == PTYPE_ALTER) return bind(state, pdu, length, out, room);

    if(pdu[2] != PTYPE_REQUEST || length < REQUEST_HEADER) return 0;

    if(!state->bound || get16(pdu + 20) != state->context || (pdu[3] & (PFC_FIRST | PFC_LAST)) != 3)
        return fault(pdu, FAULT_PROTOCOL, out, room);

    size_t stub_at = REQUEST_HEADER + (pdu[3] & PFC_OBJECT_UUID ? 16 : 0);
    reader r       = {pdu, stub_at, length, false};

    // The answer's stub, then its fragments around it.
    static uint8_t stub[16384];
    writer         w = {stub, 0, sizeof(stub), false, 0x00020000u};

    switch(get16(pdu + 22))
    {
        case OPNUM_SHARE_ENUM:
        case OPNUM_SHARE_ENUM_STICKY:
            share_enum(&r, shares, &w);
            break;
        case OPNUM_SHARE_INFO:
            share_info(&r, shares, &w);
            break;
        case OPNUM_SERVER_INFO:
            server_info(&r, shares, &w);
            break;
        default:
            return fault(pdu, FAULT_OP_RANGE, out, room);
    }

    if(r.bad || w.full) return fault(pdu, FAULT_PROTOCOL, out, room);

    size_t per = state->max_fragment - REQUEST_HEADER, n = 0;

    for(size_t done = 0; done < w.length || !done;)
    {
        size_t part = w.length - done < per ? w.length - done : per;

        if(n + REQUEST_HEADER + part > room) return 0;

        uint8_t *f = out + n;

        header(f, PTYPE_RESPONSE, (uint8_t)((!done ? PFC_FIRST : 0) | (done + part == w.length ? PFC_LAST : 0)),
               (uint16_t)(REQUEST_HEADER + part), get32(pdu + 12));
        put32(f + 16, (uint32_t)(w.length - done));
        put16(f + 20, state->context);
        f[22] = 0;
        f[23] = 0;
        memcpy(f + REQUEST_HEADER, stub + done, part);
        n += REQUEST_HEADER + part;
        done += part;

        if(!w.length) break;
    }

    return n;
}