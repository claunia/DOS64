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
 * @brief DCE/RPC over SMB2 named pipes (C706, MS-RPCE), and SRVSVC's NetrShareEnum (MS-SRVS 3.1.4.8).
 *
 * The PDUs are the connection-oriented ones, little-endian, in the NDR transfer syntax: a bind, then requests. A
 * request goes in one fragment; a response's fragments are gathered until the last.
 */

#include <base/string.h>
#include <smb/ntlm.h>
#include <smb/rpc.h>

#define PDU_REQUEST  0
#define PDU_RESPONSE 2
#define PDU_FAULT    3
#define PDU_BIND     11
#define PDU_BIND_ACK 12

#define FIRST_FRAGMENT 0x01
#define LAST_FRAGMENT  0x02

#define HEADER         16
#define REQUEST_HEADER 24

#define OPNUM_SHARE_ENUM 15

#define WERROR_ACCESS_DENIED 5

const smb_rpc_interface smb_rpc_srvsvc = {
    {0x4B, 0x32, 0x4F, 0xC8, 0x16, 0x70, 0x01, 0xD3, 0x12, 0x78, 0x5A, 0x47, 0xBF, 0x6E, 0xE1, 0x88},
    3, 0
};

/** NDR 2.0, the transfer syntax. */
static const smb_rpc_interface ndr = {
    {0x8A, 0x88, 0x5D, 0x04, 0x1C, 0xEB, 0x11, 0xC9, 0x9F, 0xE8, 0x08, 0x00, 0x2B, 0x10, 0x48, 0x60},
    2, 0
};

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p) { return (uint32_t)get16(p) | (uint32_t)get16(p + 2) << 16; }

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

/** A UUID, as the wire has it: its first three fields little-endian. */
static void put_uuid(uint8_t *p, const uint8_t *uuid)
{
    p[0] = uuid[3];
    p[1] = uuid[2];
    p[2] = uuid[1];
    p[3] = uuid[0];
    p[4] = uuid[5];
    p[5] = uuid[4];
    p[6] = uuid[7];
    p[7] = uuid[6];
    base_memcpy(p + 8, uuid + 8, 8);
}

static void put_header(uint8_t *p, uint8_t type, uint16_t length, uint32_t call_id)
{
    p[0] = 5;  // Version 5.0.
    p[1] = 0;
    p[2] = type;
    p[3] = FIRST_FRAGMENT | LAST_FRAGMENT;
    p[4] = 0x10;  // Little-endian, ASCII, IEEE floating point.
    p[5] = p[6] = p[7] = 0;
    put16(p + 8, length);
    put16(p + 10, 0);  // No authentication.
    put32(p + 12, call_id);
}

size_t smb_rpc_bind_pdu(uint8_t *out, size_t size, uint32_t call_id, const smb_rpc_interface *interface)
{
    const size_t length = 72;

    if(size < length) return 0;

    base_memset(out, 0, length);
    put_header(out, PDU_BIND, (uint16_t)length, call_id);
    put16(out + 16, SMB_RPC_FRAGMENT);
    put16(out + 18, SMB_RPC_FRAGMENT);
    out[24] = 1;  // One presentation context, 0, with one transfer syntax.
    out[30] = 1;
    put_uuid(out + 32, interface->uuid);
    put16(out + 48, interface->major);
    put16(out + 50, interface->minor);
    put_uuid(out + 52, ndr.uuid);
    put32(out + 68, ndr.major);
    return length;
}

bool smb_rpc_bind_accepted(const uint8_t *pdu, size_t length)
{
    if(length < 26 || pdu[0] != 5 || pdu[2] != PDU_BIND_ACK || get16(pdu + 8) > length) return false;

    length = get16(pdu + 8);

    // The secondary address, then the results, 4-byte aligned from the PDU's start.
    size_t at = 26 + get16(pdu + 24);

    at = (at + 3) & ~(size_t)3;
    return at + 6 <= length && pdu[at] >= 1 && get16(pdu + at + 4) == 0;
}

size_t smb_rpc_request_pdu(uint8_t *out, size_t size, uint32_t call_id, uint16_t opnum, const void *stub, size_t length)
{
    size_t total = REQUEST_HEADER + length;

    if(total > size || total > SMB_RPC_FRAGMENT) return 0;

    base_memmove(out + REQUEST_HEADER, stub, length);  // The stub may already be where it goes.
    put_header(out, PDU_REQUEST, (uint16_t)total, call_id);
    put32(out + 16, (uint32_t)length);  // The allocation hint: the whole stub.
    put16(out + 20, 0);                 // The presentation context.
    put16(out + 22, opnum);
    return total;
}

/** Reads one PDU from the pipe into @p buffer: its length, in @p length. */
static smb_status read_pdu(smb_rpc_pipe *pipe, uint8_t *buffer, size_t size, size_t *length)
{
    size_t got = 0;

    for(;;)
    {
        size_t     done;
        size_t     want   = size - got < SMB_MAX_IO ? size - got : SMB_MAX_IO;
        smb_status status = want ? smb_read(pipe->client, pipe->tree, pipe->fid, 0, buffer + got, want, &done)
                                 : SMB_STATUS_BUFFER_TOO_SMALL;

        if(status != SMB_STATUS_SUCCESS) return status;

        if(done == 0) return SMB_STATUS_INVALID_NETWORK_RESPONSE;

        got += done;

        if(got >= HEADER && got >= get16(buffer + 8))
        {
            *length = get16(buffer + 8);
            return *length >= HEADER ? SMB_STATUS_SUCCESS : SMB_STATUS_INVALID_NETWORK_RESPONSE;
        }
    }
}

static smb_status write_pdu(smb_rpc_pipe *pipe, const uint8_t *pdu, size_t length)
{
    size_t     done;
    smb_status status = smb_write(pipe->client, pipe->tree, pipe->fid, 0, pdu, length, &done);

    return status == SMB_STATUS_SUCCESS && done != length ? SMB_STATUS_INVALID_NETWORK_RESPONSE : status;
}

smb_status smb_rpc_open(smb_client *client, uint32_t tree, const char *name, const smb_rpc_interface *interface,
                        smb_rpc_pipe *pipe)
{
    pipe->client  = client;
    pipe->tree    = tree;
    pipe->call_id = 1;

    smb_file_info info;
    smb_status    status =
        smb_create(client, tree, name, SMB_ACCESS_READ | SMB_ACCESS_WRITE, 0, SMB_FILE_OPEN, 0, &pipe->fid, &info);

    if(status != SMB_STATUS_SUCCESS) return status;

    uint8_t pdu[256];
    size_t  length = smb_rpc_bind_pdu(pdu, sizeof(pdu), pipe->call_id++, interface);

    status = write_pdu(pipe, pdu, length);

    if(status == SMB_STATUS_SUCCESS) status = read_pdu(pipe, pdu, sizeof(pdu), &length);

    if(status == SMB_STATUS_SUCCESS && !smb_rpc_bind_accepted(pdu, length)) status = SMB_STATUS_RPC_BIND_REFUSED;

    if(status != SMB_STATUS_SUCCESS) smb_close(client, tree, pipe->fid);

    return status;
}

smb_status smb_rpc_call(smb_rpc_pipe *pipe, uint16_t opnum, const void *stub, size_t stub_length, uint8_t *response,
                        size_t size, size_t *length)
{
    *length = 0;

    uint32_t call_id = pipe->call_id++;
    size_t   pdu     = smb_rpc_request_pdu(response, size, call_id, opnum, stub, stub_length);

    if(!pdu) return SMB_STATUS_BUFFER_TOO_SMALL;

    smb_status status = write_pdu(pipe, response, pdu);

    if(status != SMB_STATUS_SUCCESS) return status;

    // Each fragment is read after the stub gathered so far, and its own stub moved down over its header.
    for(;;)
    {
        uint8_t *at = response + *length;
        size_t   fragment;

        status = read_pdu(pipe, at, size - *length, &fragment);

        if(status != SMB_STATUS_SUCCESS) return status;

        if(at[0] != 5 || get32(at + 12) != call_id) return SMB_STATUS_INVALID_NETWORK_RESPONSE;

        if(at[2] == PDU_FAULT) return fragment >= 28 ? SMB_STATUS_NOT_SUPPORTED : SMB_STATUS_INVALID_NETWORK_RESPONSE;

        if(at[2] != PDU_RESPONSE || fragment < REQUEST_HEADER) return SMB_STATUS_INVALID_NETWORK_RESPONSE;

        bool last = (at[3] & LAST_FRAGMENT) != 0;

        base_memmove(at, at + REQUEST_HEADER, fragment - REQUEST_HEADER);
        *length += fragment - REQUEST_HEADER;

        if(last) return SMB_STATUS_SUCCESS;
    }
}

void smb_rpc_close(smb_rpc_pipe *pipe) { smb_close(pipe->client, pipe->tree, pipe->fid); }

// NDR, as NetrShareEnum's stubs use it.

/** A conformant and varying string of UTF-16, with its terminator, 4-byte aligned after it. */
static size_t put_string(uint8_t *out, size_t size, size_t at, const char *text)
{
    uint8_t units[2 * 256];
    size_t  bytes = smb_utf16(text, units, sizeof(units) - 2);

    if(!bytes && *text) return 0;

    units[bytes]     = 0;
    units[bytes + 1] = 0;
    bytes += 2;

    size_t count = bytes / 2, end = (at + 12 + bytes + 3) & ~(size_t)3;

    if(end > size) return 0;

    put32(out + at, (uint32_t)count);
    put32(out + at + 4, 0);
    put32(out + at + 8, (uint32_t)count);
    base_memcpy(out + at + 12, units, bytes);
    base_memset(out + at + 12 + bytes, 0, end - (at + 12 + bytes));
    return end;
}

size_t smb_srvsvc_share_enum_request(const char *server, uint8_t *out, size_t size)
{
    if(size < 4) return 0;

    // ServerName: a unique pointer to "\\SERVER".
    char name[260] = "\\\\";

    base_strlcpy(name + 2, server, sizeof(name) - 2);
    put32(out, 0x00020000);

    size_t at = put_string(out, size, 4, name);

    if(!at || at + 28 > size) return 0;

    put32(out + at, 1);                // InfoStruct's level, 1,
    put32(out + at + 4, 1);            // its union's switch,
    put32(out + at + 8, 0x00020004);   // a pointer to SHARE_INFO_1_CONTAINER,
    put32(out + at + 12, 0);           // which has no entries yet,
    put32(out + at + 16, 0);           // nor a buffer.
    put32(out + at + 20, 0xFFFFFFFF);  // PreferedMaximumLength: all of them.
    put32(out + at + 24, 0);           // No ResumeHandle.
    return at + 28;
}

typedef struct
{
    const uint8_t *data;
    size_t         length, at;
    bool           failed;
} reader;

static uint32_t read32(reader *r)
{
    r->at = (r->at + 3) & ~(size_t)3;

    if(r->failed || r->at + 4 > r->length)
    {
        r->failed = true;
        return 0;
    }

    uint32_t v = get32(r->data + r->at);

    r->at += 4;
    return v;
}

/** A conformant and varying string, into UTF-8. */
static void read_string(reader *r, char *out, size_t size)
{
    read32(r);  // The maximum count,
    uint32_t offset = read32(r);
    uint32_t count  = read32(r);

    out[0] = 0;

    if(r->failed || offset != 0 || count > (r->length - r->at) / 2)
    {
        r->failed = true;
        return;
    }

    size_t units = count;

    while(units && get16(r->data + r->at + 2 * (units - 1)) == 0) units--;  // Without the terminator.

    if(!smb_utf8(r->data + r->at, 2 * units, out, size)) out[0] = 0;

    r->at += 2 * (size_t)count;
}

smb_status smb_srvsvc_share_enum_response(const uint8_t *stub, size_t length, smb_share_visitor visit, void *context)
{
    reader r = {stub, length, 0, false};

    if(read32(&r) != 1 || read32(&r) != 1) return SMB_STATUS_INVALID_NETWORK_RESPONSE;

    uint32_t container = read32(&r);
    uint32_t count     = 0;

    if(container)
    {
        count = read32(&r);

        uint32_t buffer = read32(&r);

        // A buffer, even empty, begins with its count.
        if(buffer)
        {
            if(read32(&r) != count) return SMB_STATUS_INVALID_NETWORK_RESPONSE;

            // The entries' fixed parts, then their strings, in order: each name, then its remark.
            size_t entries = r.at;

            r.at += 12 * (size_t)count;

            if(r.at > length) return SMB_STATUS_INVALID_NETWORK_RESPONSE;

            bool more = true;

            for(uint32_t i = 0; i < count; i++)
            {
                const uint8_t *e = stub + entries + 12 * i;
                char           name[SMB_NAME_MAX], remark[SMB_NAME_MAX];

                name[0] = remark[0] = 0;

                if(get32(e)) read_string(&r, name, sizeof(name));

                if(get32(e + 8)) read_string(&r, remark, sizeof(remark));

                if(r.failed) return SMB_STATUS_INVALID_NETWORK_RESPONSE;

                if(more) more = visit(context, name, get32(e + 4), remark);
            }
        }
    }

    read32(&r);  // TotalEntries,

    if(read32(&r)) read32(&r);  // and the resume handle.

    uint32_t error = read32(&r);

    if(r.failed) return SMB_STATUS_INVALID_NETWORK_RESPONSE;

    if(error == 0) return SMB_STATUS_SUCCESS;

    return error == WERROR_ACCESS_DENIED ? SMB_STATUS_ACCESS_DENIED : SMB_STATUS_NOT_SUPPORTED;
}

smb_status smb_share_enum(smb_client *client, const char *server, uint8_t *buffer, size_t size, smb_share_visitor visit,
                          void *context)
{
    char ipc[300] = "\\\\";

    base_strlcpy(ipc + 2, server, sizeof(ipc) - 8);
    base_strlcpy(ipc + base_strlen(ipc), "\\IPC$", sizeof(ipc) - base_strlen(ipc));

    uint32_t   tree;
    smb_status status = smb_tree_connect_ipc(client, ipc, &tree);

    if(status != SMB_STATUS_SUCCESS) return status;

    smb_rpc_pipe pipe;

    status = smb_rpc_open(client, tree, "srvsvc", &smb_rpc_srvsvc, &pipe);

    if(status == SMB_STATUS_SUCCESS)
    {
        size_t stub = size > REQUEST_HEADER
                          ? smb_srvsvc_share_enum_request(server, buffer + REQUEST_HEADER, size - REQUEST_HEADER)
                          : 0;
        size_t length;

        status = stub ? smb_rpc_call(&pipe, OPNUM_SHARE_ENUM, buffer + REQUEST_HEADER, stub, buffer, size, &length)
                      : SMB_STATUS_BUFFER_TOO_SMALL;

        if(status == SMB_STATUS_SUCCESS) status = smb_srvsvc_share_enum_response(buffer, length, visit, context);

        smb_rpc_close(&pipe);
    }

    smb_tree_disconnect(client, tree);
    return status;
}