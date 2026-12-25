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
 * @file hgfs.c
 * @brief VMware's HGFS protocol, the client's side, written from the protocol's layout as open-vm-tools' headers
 * describe it (D399).
 */

#include "hgfs.h"

#include <base/string.h>

#define ATTR_V2_SIZE 104  ///< HgfsAttrV2 on the wire.

/** A packet being written. */
typedef struct
{
    uint8_t *p;
    size_t   n, size;
    bool     over;
} writer;

static void put(writer *w, const void *data, size_t length)
{
    if(w->over || length > w->size - w->n)
    {
        w->over = true;
        return;
    }

    base_memcpy(w->p + w->n, data, length);
    w->n += length;
}

static void put8(writer *w, uint8_t v) { put(w, &v, 1); }

static void put32(writer *w, uint32_t v)
{
    uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};

    put(w, b, 4);
}

static void put64(writer *w, uint64_t v)
{
    put32(w, (uint32_t)v);
    put32(w, (uint32_t)(v >> 32));
}

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static uint64_t get64(const uint8_t *p) { return get32(p) | (uint64_t)get32(p + 4) << 32; }

/**
 * Writes a version 3 name: its length, flags, case type and handle, then the name with zeros between its components
 * and after it. A NULL @p path names the open file @p handle.
 */
static void put_name(writer *w, const char *path, uint32_t handle)
{
    if(!path)
    {
        put32(w, 0);
        put32(w, HGFS_FILE_NAME_USE_FILE_DESC);
        put32(w, 0);
        put32(w, handle);
        put8(w, 0);
        return;
    }

    size_t length = base_strlen(path);

    // Backslashes at the ends name nothing.
    while(*path == '\\') path++, length--;

    while(length && path[length - 1] == '\\') length--;

    if(length > HGFS_NAME_MAX)
    {
        w->over = true;
        return;
    }

    put32(w, (uint32_t)length);
    put32(w, 0);
    put32(w, 0);  // The host's own case: lookups are DOS64's.
    put32(w, 0);

    if(w->over || length + 1 > w->size - w->n)
    {
        w->over = true;
        return;
    }

    for(size_t i = 0; i < length; i++) w->p[w->n + i] = path[i] == '\\' ? 0 : (uint8_t)path[i];

    w->p[w->n + length] = 0;
    w->n += length + 1;
}

static void put_attr(writer *w, const hgfs_attr *a)
{
    put64(w, a->mask);
    put32(w, a->type);
    put64(w, a->size);
    put64(w, a->created);
    put64(w, a->accessed);
    put64(w, a->written);
    put64(w, a->changed);
    put8(w, a->special_perms);
    put8(w, a->owner_perms);
    put8(w, a->group_perms);
    put8(w, a->other_perms);
    put64(w, a->flags);
    put64(w, 0);  // allocationSize
    put32(w, 0);  // userId
    put32(w, 0);  // groupId
    put64(w, 0);  // hostFileId
    put32(w, 0);  // volumeId
    put32(w, a->effective_perms);
    put64(w, 0);
}

static void get_attr(const uint8_t *p, hgfs_attr *a)
{
    base_memset(a, 0, sizeof(*a));
    a->mask            = get64(p);
    a->type            = get32(p + 8);
    a->size            = get64(p + 12);
    a->created         = get64(p + 20);
    a->accessed        = get64(p + 28);
    a->written         = get64(p + 36);
    a->changed         = get64(p + 44);
    a->special_perms   = p[52];
    a->owner_perms     = p[53];
    a->group_perms     = p[54];
    a->other_perms     = p[55];
    a->flags           = get64(p + 56);
    a->effective_perms = get32(p + 92);
}

void hgfs_init(hgfs_client *client, const hgfs_transport *transport, uint8_t *buffer, size_t size)
{
    base_memset(client, 0, sizeof(*client));
    client->transport  = *transport;
    client->packet     = buffer + HGFS_HEADROOM;
    client->size       = size > HGFS_HEADROOM ? size - HGFS_HEADROOM : 0;
    client->max_packet = HGFS_LARGE_MAX;
    client->io_max     = HGFS_LARGE_MAX - 2048;
    client->next_id    = 1;

    if(client->io_max > client->size - 1024) client->io_max = (uint32_t)(client->size - 1024) & ~4095u;
}

/** Begins a request of @p op: its header, the arguments to follow. */
static writer begin(hgfs_client *client, uint32_t op)
{
    writer w = {client->packet, 0, client->size, false};

    if(client->session)
    {
        put8(&w, 1);  // The header's version.
        put8(&w, 0);
        put8(&w, 0);
        put8(&w, 0);
        put32(&w, HGFS_OP_NEW_HEADER);
        put32(&w, 0);  // packetSize, written by call().
        put32(&w, HGFS_HEADER_V4);
        put32(&w, client->next_id);
        put32(&w, op);
        put32(&w, 0);  // status
        put32(&w, 1);  // HGFS_PACKET_FLAG_REQUEST
        put32(&w, 0);  // information
        put64(&w, client->session_id);
        put64(&w, 0);
    }
    else
    {
        put32(&w, client->next_id);
        put32(&w, op);
    }

    return w;
}

/**
 * Sends the request and takes its reply: its status, and in @p results and @p length the results after its header;
 * @p need is the least they must hold.
 */
static uint32_t call(hgfs_client *client, writer *w, size_t need, const uint8_t **results, size_t *length)
{
    if(w->over) return HGFS_STATUS_NAME_TOO_LONG;

    uint32_t id = client->next_id++;

    if(client->session)
    {
        uint8_t *size = client->packet + 8;

        size[0] = (uint8_t)w->n, size[1] = (uint8_t)(w->n >> 8), size[2] = (uint8_t)(w->n >> 16);
        size[3] = (uint8_t)(w->n >> 24);
    }

    size_t got = 0;

    if(!client->transport.call(client->transport.context, client->packet, w->n, client->size, &got))
        return HGFS_STATUS_LOST;

    const uint8_t *p = client->packet;
    uint32_t       status;
    size_t         header;

    if(client->session)
    {
        if(got < HGFS_HEADER_V4 || get32(p + 4) != HGFS_OP_NEW_HEADER) return HGFS_STATUS_BAD_REPLY;

        header = get32(p + 12);

        if(header < HGFS_HEADER_V4 || header > got || get32(p + 16) != id) return HGFS_STATUS_BAD_REPLY;

        status = get32(p + 24);
    }
    else
    {
        if(got < HGFS_HEADER_V1 || get32(p) != id) return HGFS_STATUS_BAD_REPLY;

        header = HGFS_HEADER_V1;
        status = get32(p + 4);
    }

    if(results) *results = p + header;

    if(length) *length = got - header;

    if(status == HGFS_STATUS_SUCCESS && got - header < need) return HGFS_STATUS_BAD_REPLY;

    return status;
}

uint32_t hgfs_create_session(hgfs_client *client)
{
    client->session    = true;
    client->session_id = 0;

    uint32_t wanted = client->size + HGFS_HEADROOM > HGFS_LARGE_MAX ? HGFS_LARGE_MAX : (uint32_t)client->size;
    writer   w      = begin(client, HGFS_OP_CREATE_SESSION_V4);

    put32(&w, 0);       // numCapabilities
    put32(&w, wanted);  // maxPacketSize
    put32(&w, HGFS_SESSION_MAXPACKETSIZE_VALID);
    put32(&w, 0);
    put64(&w, 0);  // capabilities[1], unused

    const uint8_t *r;
    uint32_t       status = call(client, &w, 24, &r, NULL);

    if(status != HGFS_STATUS_SUCCESS)
    {
        client->session = false;
        return status;
    }

    client->session_id = get64(r);

    uint32_t most = get32(r + 12);

    if(most >= HGFS_PACKET_MAX && most < client->max_packet) client->max_packet = most;

    uint32_t io = (client->max_packet - 2048) & ~4095u;

    if(io && io < client->io_max) client->io_max = io;

    return HGFS_STATUS_SUCCESS;
}

void hgfs_destroy_session(hgfs_client *client)
{
    if(!client->session) return;

    writer w = begin(client, HGFS_OP_DESTROY_SESSION_V4);

    put64(&w, 0);
    call(client, &w, 0, NULL, NULL);
    client->session = false;
}

uint32_t hgfs_open(hgfs_client *client, const char *path, uint32_t mode, uint32_t flags, uint32_t share,
                   uint64_t attributes, uint8_t owner_perms, uint32_t *handle)
{
    writer w = begin(client, HGFS_OP_OPEN_V3);

    put64(&w, HGFS_OPEN_VALID_MODE | HGFS_OPEN_VALID_FLAGS | HGFS_OPEN_VALID_SHARE_ACCESS | HGFS_OPEN_VALID_FILE_NAME |
                  (owner_perms ? HGFS_OPEN_VALID_OWNER_PERMS : 0) | (attributes ? HGFS_OPEN_VALID_FILE_ATTR : 0));
    put32(&w, mode);
    put32(&w, flags);
    put8(&w, 0);  // specialPerms
    put8(&w, owner_perms);
    put8(&w, owner_perms & (HGFS_PERM_READ | HGFS_PERM_EXEC));  // groupPerms
    put8(&w, owner_perms & (HGFS_PERM_READ | HGFS_PERM_EXEC));  // otherPerms
    put64(&w, attributes);
    put64(&w, 0);  // allocationSize
    put32(&w, 0);  // desiredAccess
    put32(&w, share);
    put32(&w, 0);  // desiredLock: none
    put64(&w, 0);
    put64(&w, 0);
    put_name(&w, path, 0);

    const uint8_t *r;
    uint32_t       status = call(client, &w, 4, &r, NULL);

    if(status == HGFS_STATUS_SUCCESS) *handle = get32(r);

    return status;
}

uint32_t hgfs_read(hgfs_client *client, uint32_t handle, uint64_t offset, void *data, uint32_t length, uint32_t *done)
{
    *done = 0;

    if(length > client->io_max) length = client->io_max;

    writer w = begin(client, HGFS_OP_READ_V3);

    put32(&w, handle);
    put64(&w, offset);
    put32(&w, length);
    put64(&w, 0);

    const uint8_t *r;
    size_t         got;
    uint32_t       status = call(client, &w, 12, &r, &got);

    if(status != HGFS_STATUS_SUCCESS) return status;

    uint32_t actual = get32(r);

    if(actual > length || actual > got - 12) return HGFS_STATUS_BAD_REPLY;

    base_memcpy(data, r + 12, actual);
    *done = actual;
    return HGFS_STATUS_SUCCESS;
}

uint32_t hgfs_write(hgfs_client *client, uint32_t handle, uint64_t offset, const void *data, uint32_t length,
                    uint32_t *done)
{
    *done = 0;

    if(length > client->io_max) length = client->io_max;

    writer w = begin(client, HGFS_OP_WRITE_V3);

    put32(&w, handle);
    put8(&w, 0);  // flags
    put64(&w, offset);
    put32(&w, length);
    put64(&w, 0);
    put(&w, data, length);

    const uint8_t *r;
    uint32_t       status = call(client, &w, 4, &r, NULL);

    if(status != HGFS_STATUS_SUCCESS) return status;

    uint32_t actual = get32(r);

    *done = actual > length ? length : actual;
    return HGFS_STATUS_SUCCESS;
}

uint32_t hgfs_close(hgfs_client *client, uint32_t handle)
{
    writer w = begin(client, HGFS_OP_CLOSE_V3);

    put32(&w, handle);
    put64(&w, 0);
    return call(client, &w, 0, NULL, NULL);
}

uint32_t hgfs_search_open(hgfs_client *client, const char *path, uint32_t *search)
{
    writer w = begin(client, HGFS_OP_SEARCH_OPEN_V3);

    put64(&w, 0);
    put_name(&w, path, 0);

    const uint8_t *r;
    uint32_t       status = call(client, &w, 4, &r, NULL);

    if(status == HGFS_STATUS_SUCCESS) *search = get32(r);

    return status;
}

uint32_t hgfs_search_read(hgfs_client *client, uint32_t search, uint32_t index, hgfs_attr *attr, char *name,
                          size_t size)
{
    writer w = begin(client, HGFS_OP_SEARCH_READ_V3);

    put32(&w, search);
    put32(&w, index);
    put32(&w, 0);
    put64(&w, 0);

    const uint8_t *r;
    size_t         got;
    uint32_t       status = call(client, &w, 16, &r, &got);

    name[0] = '\0';

    if(status != HGFS_STATUS_SUCCESS) return status;

    // count and reserved, then the entry: nextEntry, the attributes and the name, whose empty one ends the listing.
    if(get64(r) == 0 || got < 16 + 4 + ATTR_V2_SIZE + 16) return HGFS_STATUS_SUCCESS;

    const uint8_t *e = r + 16;

    get_attr(e + 4, attr);

    const uint8_t *n      = e + 4 + ATTR_V2_SIZE;
    uint32_t       length = get32(n);

    if(length > got - (size_t)(n + 16 - r)) return HGFS_STATUS_BAD_REPLY;

    if(length >= size) return HGFS_STATUS_NAME_TOO_LONG;

    base_memcpy(name, n + 16, length);
    name[length] = '\0';
    return HGFS_STATUS_SUCCESS;
}

uint32_t hgfs_search_close(hgfs_client *client, uint32_t search)
{
    writer w = begin(client, HGFS_OP_SEARCH_CLOSE_V3);

    put32(&w, search);
    put64(&w, 0);
    return call(client, &w, 0, NULL, NULL);
}

uint32_t hgfs_getattr(hgfs_client *client, const char *path, hgfs_attr *attr)
{
    writer w = begin(client, HGFS_OP_GETATTR_V3);

    put64(&w, 0);
    put64(&w, 0);
    put_name(&w, path, 0);

    const uint8_t *r;
    uint32_t       status = call(client, &w, ATTR_V2_SIZE, &r, NULL);

    if(status == HGFS_STATUS_SUCCESS) get_attr(r, attr);

    return status;
}

uint32_t hgfs_setattr(hgfs_client *client, const char *path, uint32_t handle, const hgfs_attr *attr)
{
    writer w = begin(client, HGFS_OP_SETATTR_V3);

    put64(&w, path ? 0 : HGFS_ATTR_HINT_USE_FILE_DESC);
    put_attr(&w, attr);
    put64(&w, 0);
    put_name(&w, path, handle);
    return call(client, &w, 0, NULL, NULL);
}

uint32_t hgfs_create_dir(hgfs_client *client, const char *path, uint64_t attributes)
{
    writer w = begin(client, HGFS_OP_CREATE_DIR_V3);

    put64(&w, HGFS_CREATE_DIR_VALID_OWNER_PERMS | HGFS_CREATE_DIR_VALID_FILE_NAME |
                  (attributes ? HGFS_CREATE_DIR_VALID_FILE_ATTR : 0));
    put8(&w, 0);
    put8(&w, HGFS_PERM_READ | HGFS_PERM_WRITE | HGFS_PERM_EXEC);
    put8(&w, 0);
    put8(&w, 0);
    put64(&w, attributes);
    put_name(&w, path, 0);
    return call(client, &w, 0, NULL, NULL);
}

uint32_t hgfs_delete(hgfs_client *client, const char *path, bool directory)
{
    writer w = begin(client, directory ? HGFS_OP_DELETE_DIR_V3 : HGFS_OP_DELETE_FILE_V3);

    put64(&w, 0);
    put64(&w, 0);
    put_name(&w, path, 0);
    return call(client, &w, 0, NULL, NULL);
}

uint32_t hgfs_rename(hgfs_client *client, const char *from, const char *to)
{
    writer w = begin(client, HGFS_OP_RENAME_V3);

    put64(&w, HGFS_RENAME_HINT_NO_REPLACE_EXISTING);
    put64(&w, 0);
    put_name(&w, from, 0);
    put_name(&w, to, 0);
    return call(client, &w, 0, NULL, NULL);
}

uint32_t hgfs_query_volume(hgfs_client *client, const char *path, uint64_t *free_bytes, uint64_t *total_bytes)
{
    writer w = begin(client, HGFS_OP_QUERY_VOLUME_INFO_V3);

    put64(&w, 0);
    put_name(&w, path, 0);

    const uint8_t *r;
    uint32_t       status = call(client, &w, 16, &r, NULL);

    if(status == HGFS_STATUS_SUCCESS)
    {
        *free_bytes  = get64(r);
        *total_bytes = get64(r + 8);
    }

    return status;
}

const char *hgfs_status_name(uint32_t status)
{
    static const char *const names[] = {"success",
                                        "no such file or directory",
                                        "invalid handle",
                                        "operation not permitted",
                                        "file exists",
                                        "not a directory",
                                        "directory not empty",
                                        "protocol error",
                                        "access denied",
                                        "invalid name",
                                        "generic error",
                                        "sharing violation",
                                        "no space",
                                        "operation not supported",
                                        "name too long",
                                        "invalid parameter",
                                        "not the same device",
                                        "stale session",
                                        "too many sessions",
                                        "transport error"};

    if(status < sizeof(names) / sizeof(names[0])) return names[status];

    return status == HGFS_STATUS_LOST ? "no reply" : status == HGFS_STATUS_BAD_REPLY ? "bad reply" : "unknown status";
}