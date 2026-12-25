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
 * @file shflcall.c
 * @brief The calls of VirtualBox's shared folders service over HGCM (D400).
 *
 * Each call's parameters are the service's, in its order, as VirtualBox's shflsvc.h lists them: the root and handle
 * as 32-bit and 64-bit values, strings and data as buffers.
 */

#include "shflcall.h"

#include <base/string.h>

/** A SHFLSTRING of UTF-8 with room for a path. */
typedef struct
{
    shfl_string header;
    char        text[SHFL_PATH_MAX];
} path_string;

/** Fills @p s with @p text: its bytes to pass, or 0 when it is too long. */
static uint32_t string_of(path_string *s, const char *text)
{
    size_t length = base_strlen(text);

    if(length >= sizeof(s->text)) return 0;

    s->header.size   = (uint16_t)(length + 1);
    s->header.length = (uint16_t)length;
    base_memcpy(s->text, text, length + 1);
    return (uint32_t)(sizeof(s->header) + length + 1);
}

/** Copies a SHFLSTRING the host wrote, of @p bytes bytes, into @p out: false when it is broken. */
static bool string_out(const path_string *s, uint32_t bytes, char *out, size_t size)
{
    if(bytes < sizeof(s->header) || s->header.length > bytes - sizeof(s->header) || s->header.length >= size)
        return false;

    base_memcpy(out, s->text, s->header.length);
    out[s->header.length] = 0;
    return true;
}

static hgcm_parm u32(uint32_t value) { return (hgcm_parm){.kind = HGCM_U32, .value32 = value}; }

static hgcm_parm u64(uint64_t value) { return (hgcm_parm){.kind = HGCM_U64, .value64 = value}; }

static hgcm_parm buffer(hgcm_kind kind, const void *data, uint32_t size)
{ return (hgcm_parm){.kind = kind, .data = (void *)data, .size = size}; }

int32_t shfl_connect(shfl_client *c, vmmdev_link *link)
{
    c->link   = link;
    c->client = 0;

    int32_t rc = hgcm_connect(link, SHFL_SERVICE, &c->client);

    if(rc < 0)
    {
        c->client = 0;
        return rc;
    }

    rc = hgcm_call(link, c->client, SHFL_FN_SET_UTF8, NULL, 0);

    if(rc < 0) shfl_disconnect(c);

    return rc;
}

void shfl_disconnect(shfl_client *c)
{
    if(c->client) hgcm_disconnect(c->link, c->client);

    c->client = 0;
}

int32_t shfl_query_mappings(shfl_client *c, bool automount, uint32_t *roots, uint32_t max, uint32_t *count)
{
    shfl_mapping mappings[64];

    if(max > 64) max = 64;

    hgcm_parm p[3] = {u32(SHFL_MF_UTF8 | (automount ? SHFL_MF_AUTOMOUNT : 0)), u32(max),
                      buffer(HGCM_OUT, mappings, max * (uint32_t)sizeof(shfl_mapping))};
    int32_t   rc   = hgcm_call(c->link, c->client, SHFL_FN_QUERY_MAPPINGS, p, 3);

    if(rc < 0) return rc;

    *count = p[1].value32;

    for(uint32_t i = 0; i < p[1].value32 && i < max; i++) roots[i] = mappings[i].root;

    return rc;
}

int32_t shfl_query_map_name(shfl_client *c, uint32_t root, char *name, size_t size)
{
    path_string s;

    base_memset(&s, 0, sizeof(s));
    s.header.size = sizeof(s.text);

    hgcm_parm p[2] = {u32(root), buffer(HGCM_IN_OUT, &s, sizeof(s))};
    int32_t   rc   = hgcm_call(c->link, c->client, SHFL_FN_QUERY_MAP_NAME, p, 2);

    if(rc >= 0 && !string_out(&s, sizeof(s), name, size)) rc = VERR_BUFFER_OVERFLOW;

    return rc;
}

int32_t shfl_query_map_info(shfl_client *c, uint32_t root, char *name, size_t name_size, char *mount_point,
                            size_t mount_size, uint64_t *flags)
{
    path_string n;

    struct
    {
        shfl_string header;
        char        text[64];
    } m;

    base_memset(&n, 0, sizeof(n));
    base_memset(&m, 0, sizeof(m));
    n.header.size = sizeof(n.text);
    m.header.size = sizeof(m.text);

    hgcm_parm p[5] = {u32(root), buffer(HGCM_IN_OUT, &n, sizeof(n)), buffer(HGCM_IN_OUT, &m, sizeof(m)),
                      u64(SHFL_MIQF_DRIVE_LETTER), u32(0)};
    int32_t   rc   = hgcm_call(c->link, c->client, SHFL_FN_QUERY_MAP_INFO, p, 5);

    if(rc < 0) return rc;

    if(!string_out(&n, sizeof(n), name, name_size)) return VERR_BUFFER_OVERFLOW;

    if(m.header.length >= sizeof(m.text) || m.header.length >= mount_size)
        mount_point[0] = 0;
    else
    {
        base_memcpy(mount_point, m.text, m.header.length);
        mount_point[m.header.length] = 0;
    }

    *flags = p[3].value64;
    return rc;
}

int32_t shfl_map_folder(shfl_client *c, const char *name, bool case_sensitive, uint32_t *root)
{
    path_string s;
    uint32_t    bytes = string_of(&s, name);

    if(!bytes) return VERR_FILENAME_TOO_LONG;

    hgcm_parm p[4] = {buffer(HGCM_IN, &s, bytes), u32(SHFL_ROOT_NIL), u32('\\'), u32(case_sensitive)};
    int32_t   rc   = hgcm_call(c->link, c->client, SHFL_FN_MAP_FOLDER, p, 4);

    if(rc >= 0) *root = p[1].value32;

    return rc;
}

int32_t shfl_unmap_folder(shfl_client *c, uint32_t root)
{
    hgcm_parm p[1] = {u32(root)};

    return hgcm_call(c->link, c->client, SHFL_FN_UNMAP_FOLDER, p, 1);
}

int32_t shfl_create(shfl_client *c, uint32_t root, const char *path, shfl_create_parms *parms)
{
    path_string s;
    uint32_t    bytes = string_of(&s, path);

    if(!bytes) return VERR_FILENAME_TOO_LONG;

    parms->handle = SHFL_HANDLE_NIL;
    parms->result = SHFL_NO_RESULT;

    hgcm_parm p[3] = {u32(root), buffer(HGCM_IN, &s, bytes), buffer(HGCM_IN_OUT, parms, sizeof(*parms))};

    return hgcm_call(c->link, c->client, SHFL_FN_CREATE, p, 3);
}

int32_t shfl_close(shfl_client *c, uint32_t root, uint64_t handle)
{
    hgcm_parm p[2] = {u32(root), u64(handle)};

    return hgcm_call(c->link, c->client, SHFL_FN_CLOSE, p, 2);
}

int32_t shfl_read(shfl_client *c, uint32_t root, uint64_t handle, uint64_t offset, void *data, uint32_t *length)
{
    hgcm_parm p[5] = {u32(root), u64(handle), u64(offset), u32(*length), buffer(HGCM_OUT, data, *length)};
    int32_t   rc   = hgcm_call(c->link, c->client, SHFL_FN_READ, p, 5);

    *length = rc >= 0 ? (p[3].value32 < *length ? p[3].value32 : *length) : 0;
    return rc;
}

int32_t shfl_write(shfl_client *c, uint32_t root, uint64_t handle, uint64_t offset, const void *data, uint32_t *length)
{
    hgcm_parm p[5] = {u32(root), u64(handle), u64(offset), u32(*length), buffer(HGCM_IN, data, *length)};
    int32_t   rc   = hgcm_call(c->link, c->client, SHFL_FN_WRITE, p, 5);

    *length = rc >= 0 ? (p[3].value32 < *length ? p[3].value32 : *length) : 0;
    return rc;
}

int32_t shfl_lock(shfl_client *c, uint32_t root, uint64_t handle, uint64_t offset, uint64_t length, uint32_t flags)
{
    hgcm_parm p[5] = {u32(root), u64(handle), u64(offset), u64(length), u32(flags)};

    return hgcm_call(c->link, c->client, SHFL_FN_LOCK, p, 5);
}

int32_t shfl_flush(shfl_client *c, uint32_t root, uint64_t handle)
{
    hgcm_parm p[2] = {u32(root), u64(handle)};

    return hgcm_call(c->link, c->client, SHFL_FN_FLUSH, p, 2);
}

int32_t shfl_list(shfl_client *c, uint32_t root, uint64_t handle, uint32_t flags, void *data, uint32_t *length,
                  uint32_t *count, bool *more)
{
    hgcm_parm p[8] = {
        u32(root), u64(handle), u32(flags), u32(*length), {.kind = HGCM_NONE}, buffer(HGCM_OUT, data, *length),
        u32(0),    u32(0)};
    int32_t rc = hgcm_call(c->link, c->client, SHFL_FN_LIST, p, 8);

    *length = rc >= 0 && p[3].value32 <= *length ? p[3].value32 : rc >= 0 ? *length : 0;
    *count  = rc >= 0 ? p[7].value32 : 0;
    *more   = rc >= 0 && p[6].value32;
    return rc;
}

int32_t shfl_information(shfl_client *c, uint32_t root, uint64_t handle, uint32_t flags, void *info, uint32_t *length)
{
    hgcm_parm p[5] = {u32(root), u64(handle), u32(flags), u32(*length), buffer(HGCM_IN_OUT, info, *length)};
    int32_t   rc   = hgcm_call(c->link, c->client, SHFL_FN_INFORMATION, p, 5);

    if(rc >= 0 && p[3].value32 < *length) *length = p[3].value32;

    return rc;
}

int32_t shfl_remove(shfl_client *c, uint32_t root, const char *path, uint32_t flags)
{
    path_string s;
    uint32_t    bytes = string_of(&s, path);

    if(!bytes) return VERR_FILENAME_TOO_LONG;

    hgcm_parm p[3] = {u32(root), buffer(HGCM_IN, &s, bytes), u32(flags)};

    return hgcm_call(c->link, c->client, SHFL_FN_REMOVE, p, 3);
}

int32_t shfl_rename(shfl_client *c, uint32_t root, const char *from, const char *to, uint32_t flags)
{
    path_string s, d;
    uint32_t    source = string_of(&s, from), destination = string_of(&d, to);

    if(!source || !destination) return VERR_FILENAME_TOO_LONG;

    hgcm_parm p[4] = {u32(root), buffer(HGCM_IN, &s, source), buffer(HGCM_IN, &d, destination), u32(flags)};

    return hgcm_call(c->link, c->client, SHFL_FN_RENAME, p, 4);
}