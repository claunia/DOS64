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
 * @file afpcall.c
 * @brief AFP's volume, directory, file and fork commands, from Apple's AFP Reference and, for AFP 2's forms, Inside
 * AppleTalk (D398).
 */

#include "afpcall.h"

#include <base/string.h>
#include "afpproto.h"

/** A request being written into the client's buffer: sticky once it runs out of room. */
typedef struct
{
    uint8_t *data;
    size_t   length;
    bool     full;
} request;

static void begin(afp_client *client, request *r, uint8_t command, uint8_t flag)
{
    r->data    = client->request;
    r->data[0] = command;
    r->data[1] = flag;
    r->length  = 2;
    r->full    = false;
}

static void put(request *r, const void *bytes, size_t length)
{
    if(r->full || r->length + length > AFP_REQUEST_MAX)
    {
        r->full = true;
        return;
    }

    if(length) base_memcpy(r->data + r->length, bytes, length);

    r->length += length;
}

static void put8(request *r, uint8_t value) { put(r, &value, 1); }

static void put16(request *r, uint16_t value)
{
    uint8_t bytes[2] = {(uint8_t)(value >> 8), (uint8_t)value};

    put(r, bytes, 2);
}

static void put32(request *r, uint32_t value)
{
    uint8_t bytes[4] = {(uint8_t)(value >> 24), (uint8_t)(value >> 16), (uint8_t)(value >> 8), (uint8_t)value};

    put(r, bytes, 4);
}

static void put64(request *r, uint64_t value)
{
    put32(r, (uint32_t)(value >> 32));
    put32(r, (uint32_t)value);
}

/** A zero byte where the request's length is odd, so that what follows starts at an even offset. */
static void align(request *r)
{
    if(r->length & 1) put8(r, 0);
}

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static uint64_t get64(const uint8_t *p) { return (uint64_t)get32(p) << 32 | get32(p + 4); }

static bool afp3(const afp_client *client) { return client->version >= AFP_VERSION_3_0; }

/**
 * A pathname of one name: AFP 3's AFPName (type 3, the text encoding hint, a 16-bit length, UTF-8) or AFP 2's Long
 * Name (type 2, a Pascal string). The caller made the name the server's spelling.
 */
static void put_path(const afp_client *client, request *r, const char *name, size_t length)
{
    if(afp3(client))
    {
        if(length > AFP_NAME_MAX) r->full = true;
        put8(r, AFP_UTF8_NAME);
        put32(r, client->encoding_hint);
        put16(r, (uint16_t)length);
    }
    else
    {
        if(length > AFP_LONG_NAME_MAX) r->full = true;
        put8(r, AFP_LONG_NAME);
        put8(r, (uint8_t)length);
    }
    put(r, name, length);
}

/** Sends @p r and gives the reply's result code, or an AFP_E_* one. */
static int32_t send_request(afp_client *client, request *r)
{
    if(r->full) return AFP_E_NAME_TOO_LONG;

    dsi_status status = dsi_command(client->dsi, r->data, r->length);

    return status == DSI_OK ? client->dsi->error : AFP_E_DSI(status);
}

uint16_t afp_file_bitmap(const afp_client *client, bool unix_privileges)
{
    uint16_t bitmap = AFP_FD_ATTRIBUTES | AFP_FD_PARENT_DIR_ID | AFP_FD_CREATE_DATE | AFP_FD_MOD_DATE | AFP_FD_NODE_ID;

    if(!afp3(client)) return bitmap | AFP_FD_LONG_NAME | AFP_FILE_DATA_FORK_LEN;

    bitmap |= AFP_FD_UTF8_NAME | AFP_FILE_EXT_DATA_FORK_LEN;
    return unix_privileges ? bitmap | AFP_FD_UNIX_PRIVS : bitmap;
}

uint16_t afp_dir_bitmap(const afp_client *client, bool unix_privileges)
{
    uint16_t bitmap = AFP_FD_ATTRIBUTES | AFP_FD_PARENT_DIR_ID | AFP_FD_CREATE_DATE | AFP_FD_MOD_DATE | AFP_FD_NODE_ID;

    if(!afp3(client)) return bitmap | AFP_FD_LONG_NAME;

    bitmap |= AFP_FD_UTF8_NAME;
    return unix_privileges ? bitmap | AFP_FD_UNIX_PRIVS : bitmap;
}

uint16_t afp_volume_bitmap(const afp_client *client)
{
    uint16_t bitmap =
        AFP_VOL_ATTRIBUTES | AFP_VOL_SIGNATURE | AFP_VOL_CREATE_DATE | AFP_VOL_MOD_DATE | AFP_VOL_ID | AFP_VOL_NAME;

    // The 64-bit counts came with AFP 2.2; before it the 32-bit ones.
    if(client->version >= AFP_VERSION_2_2) return bitmap | AFP_VOL_EXT_BYTES_FREE | AFP_VOL_EXT_BYTES_TOTAL;
    return bitmap | AFP_VOL_BYTES_FREE | AFP_VOL_BYTES_TOTAL;
}

int32_t afp_get_srvr_parms(afp_client *client, int32_t *server_time, afp_volume_name *volumes, size_t max,
                           size_t *count)
{
    request r;

    begin(client, &r, AFP_GET_SRVR_PARMS, 0);

    int32_t result = send_request(client, &r);

    if(result != AFP_NO_ERR) return result;

    const uint8_t *reply  = client->dsi->buffer;
    size_t         length = client->dsi->length;

    if(length < 5) return AFP_E_BAD_REPLY;

    *server_time = (int32_t)get32(reply);
    *count       = reply[4];

    size_t position = 5;

    for(size_t i = 0; i < *count; i++)
    {
        if(position + 2 > length || position + 2 + reply[position + 1] > length) return AFP_E_BAD_REPLY;
        if(i < max)
        {
            volumes[i].flags  = reply[position];
            volumes[i].length = reply[position + 1];
            base_memcpy(volumes[i].name, reply + position + 2, volumes[i].length);
            volumes[i].name[volumes[i].length] = 0;
        }
        position += 2 + reply[position + 1];
    }

    return AFP_NO_ERR;
}

/** Reads a volume's parameters of @p bitmap, @p params of @p length bytes, from the parameters' start. */
static bool parse_volume(uint16_t bitmap, const uint8_t *params, size_t length, afp_volume *out)
{
    size_t position = 0;

    base_memset(out, 0, sizeof(*out));

    for(uint16_t bit = 1; bit; bit <<= 1)
    {
        if(!(bitmap & bit)) continue;

        size_t size = 2;

        if(bit == AFP_VOL_CREATE_DATE || bit == AFP_VOL_MOD_DATE || bit == AFP_VOL_BACKUP_DATE ||
           bit == AFP_VOL_BYTES_FREE || bit == AFP_VOL_BYTES_TOTAL || bit == AFP_VOL_BLOCK_SIZE)
            size = 4;
        else if(bit == AFP_VOL_EXT_BYTES_FREE || bit == AFP_VOL_EXT_BYTES_TOTAL)
            size = 8;
        else if(bit > AFP_VOL_BLOCK_SIZE)
            return false;
        if(position + size > length) return false;

        const uint8_t *p = params + position;

        switch(bit)
        {
            case AFP_VOL_ATTRIBUTES:
                out->attributes = get16(p);
                break;
            case AFP_VOL_SIGNATURE:
                out->signature = get16(p);
                break;
            case AFP_VOL_CREATE_DATE:
                out->created = (int32_t)get32(p);
                break;
            case AFP_VOL_MOD_DATE:
                out->modified = (int32_t)get32(p);
                break;
            case AFP_VOL_BACKUP_DATE:
                out->backup = (int32_t)get32(p);
                break;
            case AFP_VOL_ID:
                out->id = get16(p);
                break;
            case AFP_VOL_BYTES_FREE:
                if(!(bitmap & AFP_VOL_EXT_BYTES_FREE)) out->bytes_free = get32(p);
                break;
            case AFP_VOL_BYTES_TOTAL:
                if(!(bitmap & AFP_VOL_EXT_BYTES_TOTAL)) out->bytes_total = get32(p);
                break;
            case AFP_VOL_NAME:
            {
                size_t offset = get16(p);

                if(offset >= length || offset + 1 + params[offset] > length) return false;
                out->name_length = params[offset];
                base_memcpy(out->name, params + offset + 1, out->name_length);
                out->name[out->name_length] = 0;
                break;
            }
            case AFP_VOL_EXT_BYTES_FREE:
                out->bytes_free = get64(p);
                break;
            case AFP_VOL_EXT_BYTES_TOTAL:
                out->bytes_total = get64(p);
                break;
            case AFP_VOL_BLOCK_SIZE:
                out->block_size = get32(p);
                break;
        }
        position += size;
    }

    return true;
}

/** Reads a reply of a bitmap and a volume's parameters. */
static int32_t volume_reply(afp_client *client, afp_volume *out)
{
    const uint8_t *reply = client->dsi->buffer;

    if(client->dsi->length < 2) return AFP_E_BAD_REPLY;

    return parse_volume(get16(reply), reply + 2, client->dsi->length - 2, out) ? AFP_NO_ERR : AFP_E_BAD_REPLY;
}

int32_t afp_open_vol(afp_client *client, const afp_volume_name *volume, uint16_t bitmap, const uint8_t *password,
                     size_t password_length, afp_volume *out)
{
    request r;

    if(password && password_length > 8) return AFP_E_PASSWORD_TOO_LONG;

    begin(client, &r, AFP_OPEN_VOL, 0);
    put16(&r, bitmap);
    put8(&r, volume->length);
    put(&r, volume->name, volume->length);
    if(password)
    {
        // Eight bytes, padded with zeros, at an even offset.
        uint8_t padded[8] = {0};

        base_memcpy(padded, password, password_length);
        align(&r);
        put(&r, padded, 8);
    }

    int32_t result = send_request(client, &r);

    if(password) base_memset(client->request, 0, r.length);
    if(result == AFP_ACCESS_DENIED && (volume->flags & AFP_SRVR_VOLUME_HAS_PASSWORD)) return AFP_E_VOLUME_PASSWORD;
    if(result != AFP_NO_ERR) return result;

    return volume_reply(client, out);
}

int32_t afp_close_vol(afp_client *client, uint16_t volume)
{
    request r;

    begin(client, &r, AFP_CLOSE_VOL, 0);
    put16(&r, volume);
    return send_request(client, &r);
}

int32_t afp_get_vol_parms(afp_client *client, uint16_t volume, uint16_t bitmap, afp_volume *out)
{
    request r;

    begin(client, &r, AFP_GET_VOL_PARMS, 0);
    put16(&r, volume);
    put16(&r, bitmap);

    int32_t result = send_request(client, &r);

    return result == AFP_NO_ERR ? volume_reply(client, out) : result;
}

int32_t afp_flush(afp_client *client, uint16_t volume)
{
    request r;

    begin(client, &r, AFP_FLUSH, 0);
    put16(&r, volume);
    return send_request(client, &r);
}

/** Copies a name of @p length bytes at @p name into @p out, when it is within the @p end of the parameters. */
static bool take_name(const uint8_t *name, size_t length, const uint8_t *end, afp_entry *out)
{
    if(name + length > end || length > AFP_NAME_MAX) return false;

    base_memcpy(out->name, name, length);
    out->name[length] = 0;
    out->name_length  = (uint16_t)length;
    return true;
}

/**
 * Reads a file's or directory's parameters of @p bitmap, @p params of @p length bytes, from the parameters' start,
 * where the offsets of the names count from.
 */
static bool parse_entry(uint16_t bitmap, bool directory, const uint8_t *params, size_t length, afp_entry *out)
{
    const uint8_t *end      = params + length;
    size_t         position = 0;

    base_memset(out, 0, sizeof(*out));
    out->directory = directory;

    for(uint32_t bit = 1; bit <= 0x8000; bit <<= 1)
    {
        if(!(bitmap & bit)) continue;

        size_t size;

        switch(bit)
        {
            case AFP_FD_ATTRIBUTES:
            case AFP_FD_LONG_NAME:
            case AFP_FD_SHORT_NAME:
                size = 2;
                break;
            case AFP_FD_FINDER_INFO:
                size = 32;
                break;
            case AFP_FD_UTF8_NAME:
                size = 6;  // the offset, then four bytes of padding
                break;
            case AFP_FD_UNIX_PRIVS:
                size = 16;
                break;
            case AFP_DIR_OFFSPRING_COUNT:  // and AFP_FILE_DATA_FORK_LEN
                size = directory ? 2 : 4;
                break;
            case AFP_DIR_GROUP_ID:  // and AFP_FILE_EXT_DATA_FORK_LEN
                size = directory ? 4 : 8;
                break;
            case AFP_DIR_ACCESS_RIGHTS:  // and AFP_FILE_LAUNCH_LIMIT
                size = directory ? 4 : 2;
                break;
            case AFP_FILE_EXT_RSRC_FORK_LEN:
                if(directory) return false;
                size = 8;
                break;
            default:
                size = 4;
                break;
        }
        if(position + size > length) return false;

        const uint8_t *p = params + position;

        switch(bit)
        {
            case AFP_FD_ATTRIBUTES:
                out->attributes = get16(p);
                break;
            case AFP_FD_PARENT_DIR_ID:
                out->parent_id = get32(p);
                break;
            case AFP_FD_CREATE_DATE:
                out->created = (int32_t)get32(p);
                break;
            case AFP_FD_MOD_DATE:
                out->modified = (int32_t)get32(p);
                break;
            case AFP_FD_BACKUP_DATE:
                out->backup = (int32_t)get32(p);
                break;
            case AFP_FD_FINDER_INFO:
                base_memcpy(out->finder_info, p, 32);
                break;
            case AFP_FD_LONG_NAME:
            {
                size_t offset = get16(p);

                if(offset >= length || !take_name(params + offset + 1, params[offset], end, out)) return false;
                break;
            }
            case AFP_FD_NODE_ID:
                out->node_id = get32(p);
                break;
            case AFP_DIR_OFFSPRING_COUNT:
                if(directory)
                    out->offspring = get16(p);
                else if(!(bitmap & AFP_FILE_EXT_DATA_FORK_LEN))
                    out->data_length = get32(p);
                break;
            case AFP_DIR_OWNER_ID:
                if(directory)
                    out->owner_id = get32(p);
                else if(!(bitmap & AFP_FILE_EXT_RSRC_FORK_LEN))
                    out->resource_length = get32(p);
                break;
            case AFP_DIR_GROUP_ID:
                if(directory)
                    out->group_id = get32(p);
                else
                    out->data_length = get64(p);
                break;
            case AFP_DIR_ACCESS_RIGHTS:
                if(directory) out->access_rights = get32(p);
                break;
            case AFP_FD_UTF8_NAME:
            {
                // The text encoding hint, a 16-bit length and the name.
                size_t offset = get16(p);

                if(offset + 6 > length || !take_name(params + offset + 6, get16(params + offset + 4), end, out))
                    return false;
                break;
            }
            case AFP_FILE_EXT_RSRC_FORK_LEN:
                out->resource_length = get64(p);
                break;
            case AFP_FD_UNIX_PRIVS:
                out->unix_uid    = get32(p);
                out->unix_gid    = get32(p + 4);
                out->unix_mode   = get32(p + 8);
                out->unix_access = get32(p + 12);
                break;
        }
        position += size;
    }

    return true;
}

int32_t afp_enumerate(afp_client *client, uint16_t volume, uint32_t dir, uint32_t start, uint16_t count,
                      uint16_t file_bitmap, uint16_t dir_bitmap, afp_entry_callback callback, void *context,
                      uint16_t *got)
{
    request r;
    size_t  max_reply = client->dsi->size;
    bool    ext2      = client->version >= AFP_VERSION_3_1;
    bool    ext       = afp3(client);

    *got = 0;

    // FPEnumerate's and FPEnumerateExt's start index and reply size are 16-bit, signed.
    if(!ext2 && max_reply > 0x7FFF) max_reply = 0x7FFF;
    if(!ext2 && start > 0x7FFF) return AFP_E_OUT_OF_RANGE;

    begin(client, &r, ext2 ? AFP_ENUMERATE_EXT2 : ext ? AFP_ENUMERATE_EXT : AFP_ENUMERATE, 0);
    put16(&r, volume);
    put32(&r, dir);
    put16(&r, file_bitmap);
    put16(&r, dir_bitmap);
    put16(&r, count);
    if(ext2)
    {
        put32(&r, start);
        put32(&r, (uint32_t)max_reply);
    }
    else
    {
        put16(&r, (uint16_t)start);
        put16(&r, (uint16_t)max_reply);
    }
    put_path(client, &r, "", 0);

    int32_t result = send_request(client, &r);

    if(result != AFP_NO_ERR) return result;

    const uint8_t *reply  = client->dsi->buffer;
    size_t         length = client->dsi->length;

    if(length < 6) return AFP_E_BAD_REPLY;

    uint16_t actual   = get16(reply + 4);
    size_t   position = 6;

    // Each entry: its length (16-bit on the Ext commands, 8-bit on FPEnumerate, counting itself), the directory
    // flag, a pad byte on the Ext commands, then the parameters.
    for(uint16_t i = 0; i < actual; i++)
    {
        size_t header = ext ? 4 : 2;

        if(position + header > length) return AFP_E_BAD_REPLY;

        size_t entry_length = ext ? get16(reply + position) : reply[position];
        bool   directory    = (reply[position + (ext ? 2 : 1)] & 0x80) != 0;

        if(entry_length < header || position + entry_length > length) return AFP_E_BAD_REPLY;

        afp_entry entry;

        if(!parse_entry(directory ? dir_bitmap : file_bitmap, directory, reply + position + header,
                        entry_length - header, &entry))
            return AFP_E_BAD_REPLY;
        (*got)++;
        if(!callback(context, &entry)) break;
        position += entry_length;
    }

    return AFP_NO_ERR;
}

int32_t afp_get_file_dir_parms(afp_client *client, uint16_t volume, uint32_t dir, const char *name, size_t length,
                               uint16_t file_bitmap, uint16_t dir_bitmap, afp_entry *out)
{
    request r;

    begin(client, &r, AFP_GET_FILE_DIR_PARMS, 0);
    put16(&r, volume);
    put32(&r, dir);
    put16(&r, file_bitmap);
    put16(&r, dir_bitmap);
    put_path(client, &r, name, length);

    int32_t result = send_request(client, &r);

    if(result != AFP_NO_ERR) return result;

    // The bitmaps, the directory flag and a pad byte, then the parameters.
    const uint8_t *reply = client->dsi->buffer;

    if(client->dsi->length < 6) return AFP_E_BAD_REPLY;

    bool directory = (reply[4] & 0x80) != 0;

    return parse_entry(directory ? get16(reply + 2) : get16(reply), directory, reply + 6, client->dsi->length - 6, out)
               ? AFP_NO_ERR
               : AFP_E_BAD_REPLY;
}

int32_t afp_set_parms(afp_client *client, uint8_t command, uint16_t volume, uint32_t dir, const char *name,
                      size_t length, uint16_t bitmap, const afp_entry *in)
{
    request r;

    begin(client, &r, command, 0);
    put16(&r, volume);
    put32(&r, dir);
    put16(&r, bitmap);
    put_path(client, &r, name, length);
    align(&r);

    // The settable parameters, in the bitmap's order.
    if(bitmap & AFP_FD_ATTRIBUTES) put16(&r, in->attributes);
    if(bitmap & AFP_FD_CREATE_DATE) put32(&r, (uint32_t)in->created);
    if(bitmap & AFP_FD_MOD_DATE) put32(&r, (uint32_t)in->modified);
    if(bitmap & AFP_FD_BACKUP_DATE) put32(&r, (uint32_t)in->backup);
    if(bitmap & AFP_FD_FINDER_INFO) put(&r, in->finder_info, 32);
    if(command == AFP_SET_DIR_PARMS)
    {
        if(bitmap & AFP_DIR_OWNER_ID) put32(&r, in->owner_id);
        if(bitmap & AFP_DIR_GROUP_ID) put32(&r, in->group_id);
        if(bitmap & AFP_DIR_ACCESS_RIGHTS) put32(&r, in->access_rights);
    }
    if(bitmap & AFP_FD_UNIX_PRIVS)
    {
        put32(&r, in->unix_uid);
        put32(&r, in->unix_gid);
        put32(&r, in->unix_mode);
        put32(&r, in->unix_access);
    }

    return send_request(client, &r);
}

int32_t afp_open_fork(afp_client *client, uint16_t volume, uint32_t dir, const char *name, size_t length,
                      uint16_t access, uint16_t bitmap, uint16_t *fork, afp_entry *out)
{
    request r;

    begin(client, &r, AFP_OPEN_FORK, 0);
    put16(&r, volume);
    put32(&r, dir);
    put16(&r, bitmap);
    put16(&r, access);
    put_path(client, &r, name, length);

    int32_t result = send_request(client, &r);

    if(result != AFP_NO_ERR) return result;

    // The bitmap, the fork's reference, then the file's parameters.
    const uint8_t *reply = client->dsi->buffer;

    if(client->dsi->length < 4) return AFP_E_BAD_REPLY;

    *fork = get16(reply + 2);
    if(out && !parse_entry(get16(reply), false, reply + 4, client->dsi->length - 4, out)) return AFP_E_BAD_REPLY;
    return AFP_NO_ERR;
}

static int32_t fork_call(afp_client *client, uint8_t command, uint16_t fork)
{
    request r;

    begin(client, &r, command, 0);
    put16(&r, fork);
    return send_request(client, &r);
}

int32_t afp_close_fork(afp_client *client, uint16_t fork) { return fork_call(client, AFP_CLOSE_FORK, fork); }

int32_t afp_flush_fork(afp_client *client, uint16_t fork) { return fork_call(client, AFP_FLUSH_FORK, fork); }

int32_t afp_read(afp_client *client, uint16_t fork, uint64_t offset, void *data, size_t count, size_t *got)
{
    *got = 0;

    while(*got < count)
    {
        request  r;
        size_t   chunk    = count - *got;
        uint64_t position = offset + *got;

        if(chunk > client->dsi->size) chunk = client->dsi->size;
        if(afp3(client))
        {
            begin(client, &r, AFP_READ_EXT, 0);
            put16(&r, fork);
            put64(&r, position);
            put64(&r, chunk);
        }
        else
        {
            if(position + chunk > 0x7FFFFFFF)
            {
                if(position >= 0x7FFFFFFF) return *got ? AFP_NO_ERR : AFP_E_OUT_OF_RANGE;
                chunk = 0x7FFFFFFF - position;
            }
            begin(client, &r, AFP_READ, 0);
            put16(&r, fork);
            put32(&r, (uint32_t)position);
            put32(&r, (uint32_t)chunk);
            put8(&r, 0);  // no newline mask
            put8(&r, 0);
        }

        int32_t result = send_request(client, &r);

        if(result != AFP_NO_ERR && result != AFP_EOF_ERR) return result;

        size_t length = client->dsi->length;

        if(length > chunk) return AFP_E_BAD_REPLY;
        base_memcpy((uint8_t *)data + *got, client->dsi->buffer, length);
        *got += length;
        if(result == AFP_EOF_ERR || length < chunk) break;
    }

    return AFP_NO_ERR;
}

int32_t afp_write(afp_client *client, uint16_t fork, uint64_t offset, const void *data, size_t count, size_t *written)
{
    size_t room = client->dsi->server_quantum;

    // At most the server's quantum and the session's buffer, the request included.
    if(room > client->dsi->size) room = client->dsi->size;
    room -= afp3(client) ? 20 : 12;
    *written = 0;

    while(*written < count)
    {
        request  r;
        size_t   chunk    = count - *written;
        uint64_t position = offset + *written;

        if(chunk > room) chunk = room;
        if(afp3(client))
        {
            begin(client, &r, AFP_WRITE_EXT, 0);
            put16(&r, fork);
            put64(&r, position);
            put64(&r, chunk);
        }
        else
        {
            if(position + chunk > 0x7FFFFFFF) return AFP_E_OUT_OF_RANGE;
            begin(client, &r, AFP_WRITE, 0);
            put16(&r, fork);
            put32(&r, (uint32_t)position);
            put32(&r, (uint32_t)chunk);
        }

        dsi_status status = dsi_write(client->dsi, r.data, r.length, (const uint8_t *)data + *written, chunk);

        if(status != DSI_OK) return AFP_E_DSI(status);
        if(client->dsi->error != AFP_NO_ERR) return client->dsi->error;

        // The reply is the byte after the last one written.
        size_t   size = afp3(client) ? 8 : 4;
        uint64_t last;

        if(client->dsi->length < size) return AFP_E_BAD_REPLY;
        last = afp3(client) ? get64(client->dsi->buffer) : get32(client->dsi->buffer);
        if(last <= position || last > position + chunk) return AFP_E_BAD_REPLY;
        *written += (size_t)(last - position);
        if(last < position + chunk) break;
    }

    return AFP_NO_ERR;
}

int32_t afp_get_fork_parms(afp_client *client, uint16_t fork, uint16_t bitmap, afp_entry *out)
{
    request r;

    begin(client, &r, AFP_GET_FORK_PARMS, 0);
    put16(&r, fork);
    put16(&r, bitmap);

    int32_t result = send_request(client, &r);

    if(result != AFP_NO_ERR) return result;
    if(client->dsi->length < 2) return AFP_E_BAD_REPLY;

    return parse_entry(get16(client->dsi->buffer), false, client->dsi->buffer + 2, client->dsi->length - 2, out)
               ? AFP_NO_ERR
               : AFP_E_BAD_REPLY;
}

int32_t afp_set_fork_length(afp_client *client, uint16_t fork, uint64_t length)
{
    request r;

    begin(client, &r, AFP_SET_FORK_PARMS, 0);
    put16(&r, fork);
    if(afp3(client))
    {
        put16(&r, AFP_FILE_EXT_DATA_FORK_LEN);
        put64(&r, length);
    }
    else
    {
        if(length > 0x7FFFFFFF) return AFP_E_OUT_OF_RANGE;
        put16(&r, AFP_FILE_DATA_FORK_LEN);
        put32(&r, (uint32_t)length);
    }
    return send_request(client, &r);
}

int32_t afp_byte_range_lock(afp_client *client, uint16_t fork, bool unlock, uint64_t offset, uint64_t length)
{
    request r;

    if(afp3(client))
    {
        begin(client, &r, AFP_BYTE_RANGE_LOCK_EXT, unlock ? AFP_LOCK_UNLOCK : 0);
        put16(&r, fork);
        put64(&r, offset);
        put64(&r, length);
    }
    else
    {
        if(offset > 0x7FFFFFFF || length > 0x7FFFFFFF || offset + length > 0x80000000ull) return AFP_E_OUT_OF_RANGE;
        begin(client, &r, AFP_BYTE_RANGE_LOCK, unlock ? AFP_LOCK_UNLOCK : 0);
        put16(&r, fork);
        put32(&r, (uint32_t)offset);
        put32(&r, (uint32_t)length);
    }
    return send_request(client, &r);
}

int32_t afp_create_file(afp_client *client, uint16_t volume, uint32_t dir, const char *name, size_t length, bool hard)
{
    request r;

    begin(client, &r, AFP_CREATE_FILE, hard ? AFP_CREATE_HARD : 0);
    put16(&r, volume);
    put32(&r, dir);
    put_path(client, &r, name, length);
    return send_request(client, &r);
}

int32_t afp_create_dir(afp_client *client, uint16_t volume, uint32_t dir, const char *name, size_t length, uint32_t *id)
{
    request r;

    begin(client, &r, AFP_CREATE_DIR, 0);
    put16(&r, volume);
    put32(&r, dir);
    put_path(client, &r, name, length);

    int32_t result = send_request(client, &r);

    if(result != AFP_NO_ERR) return result;
    if(client->dsi->length < 4) return AFP_E_BAD_REPLY;

    *id = get32(client->dsi->buffer);
    return AFP_NO_ERR;
}

int32_t afp_delete(afp_client *client, uint16_t volume, uint32_t dir, const char *name, size_t length)
{
    request r;

    begin(client, &r, AFP_DELETE, 0);
    put16(&r, volume);
    put32(&r, dir);
    put_path(client, &r, name, length);
    return send_request(client, &r);
}

int32_t afp_move_and_rename(afp_client *client, uint16_t volume, uint32_t dir, const char *name, size_t length,
                            uint32_t to, const char *new_name, size_t new_length)
{
    request r;

    begin(client, &r, AFP_MOVE_AND_RENAME, 0);
    put16(&r, volume);
    put32(&r, dir);
    put32(&r, to);
    put_path(client, &r, name, length);
    put_path(client, &r, "", 0);  // the destination is the directory itself
    put_path(client, &r, new_name, new_length);
    return send_request(client, &r);
}

int32_t afp_rename(afp_client *client, uint16_t volume, uint32_t dir, const char *name, size_t length,
                   const char *new_name, size_t new_length)
{
    request r;

    begin(client, &r, AFP_RENAME, 0);
    put16(&r, volume);
    put32(&r, dir);
    put_path(client, &r, name, length);
    put_path(client, &r, new_name, new_length);
    return send_request(client, &r);
}

int32_t afp_get_user_info(afp_client *client, uint32_t *user_id)
{
    request r;

    begin(client, &r, AFP_GET_USER_INFO, AFP_USER_INFO_THIS_USER);
    put32(&r, 0);
    put16(&r, AFP_USER_INFO_USER_ID);

    int32_t result = send_request(client, &r);

    if(result != AFP_NO_ERR) return result;

    // The bitmap, then the user's ID.
    if(client->dsi->length < 6 || !(get16(client->dsi->buffer) & AFP_USER_INFO_USER_ID)) return AFP_E_BAD_REPLY;

    *user_id = get32(client->dsi->buffer + 2);
    return AFP_NO_ERR;
}

int32_t afp_get_session_token(afp_client *client, const uint8_t *id, size_t id_length, uint32_t time, uint8_t *token,
                              size_t *token_length)
{
    request r;

    // The type, the ID's length, the time, then the ID.
    begin(client, &r, AFP_GET_SESSION_TOKEN, 0);
    put16(&r, AFP_TOKEN_LOGIN_WITH_TIME_ID);
    put32(&r, (uint32_t)id_length);
    put32(&r, time);
    put(&r, id, id_length);

    int32_t result = send_request(client, &r);

    if(result != AFP_NO_ERR) return result;

    const uint8_t *reply = client->dsi->buffer;

    if(client->dsi->length < 4) return AFP_E_BAD_REPLY;

    uint32_t length = get32(reply);

    if(!length || length > AFP_TOKEN_MAX || 4 + (size_t)length > client->dsi->length) return AFP_E_BAD_REPLY;

    base_memcpy(token, reply + 4, length);
    *token_length = length;
    return AFP_NO_ERR;
}

int32_t afp_disconnect_old_session(afp_client *client, const uint8_t *token, size_t token_length)
{
    request r;

    begin(client, &r, AFP_DISCONNECT_OLD_SESSION, 0);
    put16(&r, AFP_TOKEN_LOGIN_WITHOUT_ID);
    put32(&r, (uint32_t)token_length);
    put(&r, token, token_length);
    return send_request(client, &r);
}

int32_t afp_get_srvr_msg(afp_client *client, bool server, char *out, size_t size)
{
    request r;
    bool    utf8 = afp3(client);

    begin(client, &r, AFP_GET_SRVR_MSG, 0);
    put16(&r, server ? AFP_MESSAGE_SERVER : AFP_MESSAGE_LOGIN);
    put16(&r, (uint16_t)(AFP_MESSAGE_GET | (utf8 ? AFP_MESSAGE_UTF8 : 0)));

    int32_t result = send_request(client, &r);

    if(result != AFP_NO_ERR) return result;

    // The type and the bitmap, then the message: a 16-bit length and UTF-8 where the bitmap says so, else a Pascal
    // string.
    const uint8_t *reply  = client->dsi->buffer;
    size_t         length = client->dsi->length, text, at;

    if(length < 5) return AFP_E_BAD_REPLY;

    if(get16(reply + 2) & AFP_MESSAGE_UTF8)
    {
        if(length < 6) return AFP_E_BAD_REPLY;
        text = get16(reply + 4);
        at   = 6;
    }
    else
    {
        text = reply[4];
        at   = 5;
    }

    if(at + text > length) return AFP_E_BAD_REPLY;
    if(text >= size) text = size ? size - 1 : 0;
    if(size)
    {
        base_memcpy(out, reply + at, text);
        out[text] = 0;
    }
    return AFP_NO_ERR;
}