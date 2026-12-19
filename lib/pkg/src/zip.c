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
 * @file zip.c
 * @brief ZIP archives: the central directory read, entries decompressed with Zstandard, deflate or stored, and
 * archives written with Zstandard.
 */

#include <stdlib.h>
#include <string.h>

#include <zlib.h>
#include <zstd.h>

#include <base/crc32.h>
#include <pkg/zip.h>

#define LOCAL_SIGNATURE   0x04034B50u
#define CENTRAL_SIGNATURE 0x02014B50u
#define END_SIGNATURE     0x06054B50u
#define LOCAL_SIZE        30
#define CENTRAL_SIZE      46
#define END_SIZE          22

#define FLAG_ENCRYPTED 0x0001
#define FLAG_UTF8      0x0800

/// What an archive made on DOS says of itself: "made by" MS-DOS, version 6.3 of the specification.
#define MADE_BY_DOS 63
#define NEEDS_ZSTD  63
#define NEEDS_PLAIN 20

#define CHUNK (64u * 1024u)

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p) { return get16(p) | (uint32_t)get16(p + 2) << 16; }

static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v);
    put16(p + 2, v >> 16);
}

const char *pkg_zip_message(pkg_zip_status status)
{
    switch(status)
    {
        case PKG_ZIP_OK:
            return "No error";
        case PKG_ZIP_IO_ERROR:
            return "The archive could not be read or written";
        case PKG_ZIP_NOT_ZIP:
            return "The file is not a ZIP archive";
        case PKG_ZIP_CORRUPT:
            return "The archive is damaged";
        case PKG_ZIP_UNSUPPORTED:
            return "The archive uses a feature DOS64 does not read";
        case PKG_ZIP_BAD_CRC:
            return "A file of the archive does not match its checksum";
        case PKG_ZIP_NO_MEMORY:
            return "There is not enough memory";
        default:
            return "Stopped";
    }
}

// ----- Names

/// Code page 437's characters from 0x80, for names without the UTF-8 flag, as old archivers on DOS wrote them.
static const uint16_t cp437[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7, 0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE,
    0x00EC, 0x00C4, 0x00C5, 0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9, 0x00FF, 0x00D6,
    0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192, 0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA,
    0x00BA, 0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB, 0x2591, 0x2592, 0x2593, 0x2502,
    0x2524, 0x2561, 0x2562, 0x2556, 0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510, 0x2514,
    0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F, 0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550,
    0x256C, 0x2567, 0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B, 0x256A, 0x2518, 0x250C,
    0x2588, 0x2584, 0x258C, 0x2590, 0x2580, 0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4,
    0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229, 0x2261, 0x00B1, 0x2265, 0x2264, 0x2320,
    0x2321, 0x00F7, 0x2248, 0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0};

/** Puts @p c in UTF-8 at @p out; the bytes it took. */
static size_t utf8(char *out, uint16_t c)
{
    if(c < 0x80)
    {
        out[0] = (char)c;
        return 1;
    }

    if(c < 0x800)
    {
        out[0] = (char)(0xC0 | c >> 6);
        out[1] = (char)(0x80 | (c & 0x3F));
        return 2;
    }

    out[0] = (char)(0xE0 | c >> 12);
    out[1] = (char)(0x80 | (c >> 6 & 0x3F));
    out[2] = (char)(0x80 | (c & 0x3F));
    return 3;
}

/**
 * The entry's name as DOS64 keeps it: UTF-8, with backslashes. False for a name that would go outside the directory
 * it is unpacked in: absolute, with a drive, or with ".." among its parts.
 */
static bool take_name(char *out, const uint8_t *name, size_t length, bool is_utf8)
{
    size_t at = 0;

    for(size_t i = 0; i < length; i++)
    {
        uint8_t c = name[i];

        if(at + 4 >= PKG_ZIP_NAME_MAX || !c) return false;

        if(c == '/' || c == '\\')
            out[at++] = '\\';
        else if(c < 0x80 || is_utf8)
            out[at++] = (char)c;
        else
            at += utf8(out + at, cp437[c - 0x80]);
    }

    out[at] = '\0';

    if(!at || out[0] == '\\' || strchr(out, ':')) return false;

    // No part may be "..".
    for(const char *part = out; *part;)
    {
        const char *end = strchr(part, '\\');
        size_t      n   = end ? (size_t)(end - part) : strlen(part);

        if(n == 2 && part[0] == '.' && part[1] == '.') return false;

        part += n + (end ? 1 : 0);
    }

    return true;
}

static pkg_zip_time time_of(uint16_t time, uint16_t date)
{
    return (pkg_zip_time){(uint16_t)(1980 + (date >> 9)), (uint8_t)(date >> 5 & 15), (uint8_t)(date & 31),
                          (uint8_t)(time >> 11),          (uint8_t)(time >> 5 & 63), (uint8_t)((time & 31) * 2)};
}

// ----- Reading

pkg_zip_status pkg_zip_open(pkg_zip *zip, pkg_zip_read read, void *context, uint64_t size)
{
    memset(zip, 0, sizeof(*zip));
    zip->read    = read;
    zip->context = context;
    zip->size    = size;

    if(size < END_SIZE) return PKG_ZIP_NOT_ZIP;

    // The end record is in the last 22 bytes, or before a comment of up to 64 KiB.
    size_t   tail  = size < END_SIZE + 65535 ? (size_t)size : END_SIZE + 65535;
    uint8_t *bytes = malloc(tail);

    if(!bytes) return PKG_ZIP_NO_MEMORY;

    if(!read(context, size - tail, bytes, tail))
    {
        free(bytes);
        return PKG_ZIP_IO_ERROR;
    }

    const uint8_t *end = NULL;

    for(size_t i = tail - END_SIZE + 1; i-- > 0 && !end;)
        if(get32(bytes + i) == END_SIGNATURE && i + END_SIZE + get16(bytes + i + 20) <= tail) end = bytes + i;

    if(!end)
    {
        free(bytes);
        return PKG_ZIP_NOT_ZIP;
    }

    uint32_t count = get16(end + 10), directory_size = get32(end + 12), directory = get32(end + 16);
    bool     several = get16(end + 4) || get16(end + 6) || get16(end + 8) != count;

    free(bytes);

    if(several || count == 0xFFFF || directory == 0xFFFFFFFFu) return PKG_ZIP_UNSUPPORTED;

    if((uint64_t)directory + directory_size > size) return PKG_ZIP_CORRUPT;

    uint8_t *central = malloc(directory_size ? directory_size : 1);

    zip->entries = calloc(count ? count : 1, sizeof(pkg_zip_entry));

    if(!central || !zip->entries)
    {
        free(central);
        pkg_zip_close(zip);
        return PKG_ZIP_NO_MEMORY;
    }

    if(directory_size && !read(context, directory, central, directory_size))
    {
        free(central);
        pkg_zip_close(zip);
        return PKG_ZIP_IO_ERROR;
    }

    pkg_zip_status status = PKG_ZIP_OK;
    size_t         at     = 0;

    for(uint32_t i = 0; i < count && status == PKG_ZIP_OK; i++)
    {
        const uint8_t *h = central + at;

        if(at + CENTRAL_SIZE > directory_size || get32(h) != CENTRAL_SIGNATURE)
        {
            status = PKG_ZIP_CORRUPT;
            break;
        }

        uint16_t flags = get16(h + 8), name_length = get16(h + 28);
        size_t   next = at + CENTRAL_SIZE + name_length + get16(h + 30) + get16(h + 32);

        if(next > directory_size)
        {
            status = PKG_ZIP_CORRUPT;
            break;
        }

        pkg_zip_entry *e = &zip->entries[i];

        e->method     = get16(h + 10);
        e->time       = time_of(get16(h + 12), get16(h + 14));
        e->crc32      = get32(h + 16);
        e->compressed = get32(h + 20);
        e->size       = get32(h + 24);
        e->local      = get32(h + 42);

        if(flags & FLAG_ENCRYPTED || e->compressed == 0xFFFFFFFFu || e->size == 0xFFFFFFFFu || e->local == 0xFFFFFFFFu)
            status = PKG_ZIP_UNSUPPORTED;
        else if(!take_name(e->name, h + CENTRAL_SIZE, name_length, flags & FLAG_UTF8))
            status = PKG_ZIP_CORRUPT;
        else
        {
            size_t   length = strlen(e->name);
            uint32_t made = get16(h + 4) >> 8, external = get32(h + 38);

            e->directory = e->name[length - 1] == '\\';

            // DOS's attributes when it was made on DOS (0), Windows NT (10) or OS/2 (6); Unix's mode otherwise.
            if(made == 0 || made == 6 || made == 10 || made == 11 || made == 14)
                e->attributes = (uint8_t)(external & 0x37);
            else if(made == 3 && (external >> 16 & 0170000) == 0040000)
                e->directory = true;

            if(e->directory)
            {
                e->attributes |= 0x10;

                if(e->name[length - 1] == '\\') e->name[length - 1] = '\0';
            }
        }

        at = next;
        zip->count++;
    }

    free(central);

    if(status != PKG_ZIP_OK) pkg_zip_close(zip);

    return status;
}

void pkg_zip_close(pkg_zip *zip)
{
    free(zip->entries);
    zip->entries = NULL;
    zip->count   = 0;
}

static bool same_name(const char *a, const char *b)
{
    for(;; a++, b++)
    {
        char x = *a == '/' ? '\\' : *a, y = *b == '/' ? '\\' : *b;

        if(x >= 'a' && x <= 'z') x = (char)(x - 32);
        if(y >= 'a' && y <= 'z') y = (char)(y - 32);
        if(x != y) return false;
        if(!x) return true;
    }
}

const pkg_zip_entry *pkg_zip_find(const pkg_zip *zip, const char *name)
{
    for(uint32_t i = 0; i < zip->count; i++)
        if(same_name(zip->entries[i].name, name)) return &zip->entries[i];

    return NULL;
}

/** Where an entry's data starts, after its local header. */
static pkg_zip_status data_start(const pkg_zip *zip, const pkg_zip_entry *entry, uint64_t *start)
{
    uint8_t h[LOCAL_SIZE];

    if(entry->local + LOCAL_SIZE > zip->size) return PKG_ZIP_CORRUPT;

    if(!zip->read(zip->context, entry->local, h, LOCAL_SIZE)) return PKG_ZIP_IO_ERROR;

    if(get32(h) != LOCAL_SIGNATURE) return PKG_ZIP_CORRUPT;

    *start = entry->local + LOCAL_SIZE + get16(h + 26) + get16(h + 28);

    return *start + entry->compressed <= zip->size ? PKG_ZIP_OK : PKG_ZIP_CORRUPT;
}

typedef struct
{
    pkg_zip_sink sink;
    void        *context;
    uint32_t     crc;
    uint64_t     size;
} output;

static bool emit(output *o, const void *data, size_t size)
{
    if(!size) return true;

    o->crc = base_crc32(o->crc, data, size);
    o->size += size;
    return o->sink(o->context, data, size);
}

pkg_zip_status pkg_zip_extract(const pkg_zip *zip, const pkg_zip_entry *entry, pkg_zip_sink sink, void *context)
{
    if(entry->directory) return PKG_ZIP_OK;

    if(entry->method != PKG_ZIP_STORED && entry->method != PKG_ZIP_DEFLATE && entry->method != PKG_ZIP_ZSTD)
        return PKG_ZIP_UNSUPPORTED;

    uint64_t       start;
    pkg_zip_status status = data_start(zip, entry, &start);

    if(status != PKG_ZIP_OK) return status;

    uint8_t *in = malloc(CHUNK), *out = malloc(2 * CHUNK);
    output   o = {sink, context, 0, 0};

    z_stream   z     = {0};
    ZSTD_DCtx *dctx  = NULL;
    bool       ended = entry->method == PKG_ZIP_STORED;

    if(!in || !out)
        status = PKG_ZIP_NO_MEMORY;
    else if(entry->method == PKG_ZIP_DEFLATE && inflateInit2(&z, -MAX_WBITS) != Z_OK)
        status = PKG_ZIP_NO_MEMORY;
    else if(entry->method == PKG_ZIP_ZSTD && !(dctx = ZSTD_createDCtx()))
        status = PKG_ZIP_NO_MEMORY;

    for(uint64_t done = 0; status == PKG_ZIP_OK && done < entry->compressed;)
    {
        size_t n = entry->compressed - done < CHUNK ? (size_t)(entry->compressed - done) : CHUNK;

        if(!zip->read(zip->context, start + done, in, n))
        {
            status = PKG_ZIP_IO_ERROR;
            break;
        }

        done += n;

        if(entry->method == PKG_ZIP_STORED)
        {
            if(!emit(&o, in, n)) status = PKG_ZIP_STOPPED;

            continue;
        }

        if(entry->method == PKG_ZIP_DEFLATE)
        {
            z.next_in  = in;
            z.avail_in = (uInt)n;

            // Until the input is used up, or the output stops filling the buffer.
            do
            {
                z.next_out  = out;
                z.avail_out = 2 * CHUNK;

                int result = inflate(&z, Z_NO_FLUSH);

                if(result == Z_STREAM_END)
                    ended = true;
                else if(result != Z_OK && result != Z_BUF_ERROR)
                {
                    status = PKG_ZIP_CORRUPT;
                    break;
                }

                if(!emit(&o, out, 2 * CHUNK - z.avail_out))
                {
                    status = PKG_ZIP_STOPPED;
                    break;
                }

                if(result == Z_BUF_ERROR) break;
            } while(!ended && (z.avail_in || !z.avail_out));

            continue;
        }

        ZSTD_inBuffer source = {in, n, 0};

        while(status == PKG_ZIP_OK && source.pos < source.size)
        {
            ZSTD_outBuffer target = {out, 2 * CHUNK, 0};
            size_t         result = ZSTD_decompressStream(dctx, &target, &source);

            if(ZSTD_isError(result))
                status = PKG_ZIP_CORRUPT;
            else if(!emit(&o, out, target.pos))
                status = PKG_ZIP_STOPPED;

            ended = result == 0;
        }

        // What the last input leaves in the decoder.
        while(status == PKG_ZIP_OK && done == entry->compressed && !ended)
        {
            ZSTD_inBuffer  none   = {in, 0, 0};
            ZSTD_outBuffer target = {out, 2 * CHUNK, 0};
            size_t         result = ZSTD_decompressStream(dctx, &target, &none);

            if(ZSTD_isError(result) || !target.pos)
                status = PKG_ZIP_CORRUPT;
            else if(!emit(&o, out, target.pos))
                status = PKG_ZIP_STOPPED;

            ended = result == 0;
        }
    }

    if(entry->method == PKG_ZIP_DEFLATE) inflateEnd(&z);

    ZSTD_freeDCtx(dctx);
    free(in);
    free(out);

    if(status != PKG_ZIP_OK) return status;

    if((!ended && entry->compressed) || o.size != entry->size) return PKG_ZIP_CORRUPT;

    return o.crc == entry->crc32 ? PKG_ZIP_OK : PKG_ZIP_BAD_CRC;
}

typedef struct
{
    char  *text;
    size_t used, most;
} text_buffer;

static bool append(void *context, const void *data, size_t size)
{
    text_buffer *t = context;

    if(t->used + size > t->most) return false;

    memcpy(t->text + t->used, data, size);
    t->used += size;
    return true;
}

char *pkg_zip_extract_text(const pkg_zip *zip, const pkg_zip_entry *entry, size_t most, pkg_zip_status *status)
{
    if(entry->size > most)
    {
        *status = PKG_ZIP_NO_MEMORY;
        return NULL;
    }

    text_buffer t = {malloc((size_t)entry->size + 1), 0, (size_t)entry->size};

    if(!t.text)
    {
        *status = PKG_ZIP_NO_MEMORY;
        return NULL;
    }

    *status = pkg_zip_extract(zip, entry, append, &t);

    if(*status != PKG_ZIP_OK)
    {
        free(t.text);
        return NULL;
    }

    t.text[t.used] = '\0';
    return t.text;
}

// ----- Writing

pkg_zip_status pkg_zip_create(pkg_zip_writer *writer, pkg_zip_write write, void *context, int level)
{
    memset(writer, 0, sizeof(*writer));
    writer->write   = write;
    writer->context = context;
    writer->level   = level;
    writer->in      = malloc(CHUNK);
    writer->out     = malloc(ZSTD_CStreamOutSize());

    if(!writer->in || !writer->out)
    {
        pkg_zip_abandon(writer);
        return PKG_ZIP_NO_MEMORY;
    }

    return PKG_ZIP_OK;
}

void pkg_zip_abandon(pkg_zip_writer *writer)
{
    free(writer->entries);
    free(writer->in);
    free(writer->out);
    memset(writer, 0, sizeof(*writer));
}

/** The name as the archive keeps it, with slashes, and whether it needs the UTF-8 flag; its length. */
static size_t stored_name(const pkg_zip_entry *e, char *out, bool *is_utf8)
{
    size_t n = 0;

    *is_utf8 = false;

    for(const char *p = e->name; *p; p++)
    {
        out[n++] = *p == '\\' ? '/' : *p;
        *is_utf8 = *is_utf8 || (uint8_t)*p >= 0x80;
    }

    if(e->directory) out[n++] = '/';

    return n;
}

static void dos_time(const pkg_zip_time *t, uint16_t *time, uint16_t *date)
{
    uint16_t year = t->year < 1980 ? 0 : (uint16_t)(t->year - 1980);

    *time = (uint16_t)(t->hour << 11 | t->minute << 5 | t->second / 2);
    *date = (uint16_t)(year << 9 | t->month << 5 | t->day);

    if(t->year < 1980) *date = 1 << 5 | 1;
}

/** The fields local and central headers share, from "version needed" to the extra field's length. */
static void common_fields(uint8_t *p, const pkg_zip_entry *e, bool is_utf8, size_t name_length)
{
    uint16_t time, date;

    dos_time(&e->time, &time, &date);
    put16(p, e->method == PKG_ZIP_ZSTD ? NEEDS_ZSTD : NEEDS_PLAIN);
    put16(p + 2, is_utf8 ? FLAG_UTF8 : 0);
    put16(p + 4, e->method);
    put16(p + 6, time);
    put16(p + 8, date);
    put32(p + 10, e->crc32);
    put32(p + 14, (uint32_t)e->compressed);
    put32(p + 18, (uint32_t)e->size);
    put16(p + 22, (uint32_t)name_length);
    put16(p + 24, 0);
}

static pkg_zip_status write_local(pkg_zip_writer *w, const pkg_zip_entry *e)
{
    uint8_t header[LOCAL_SIZE + PKG_ZIP_NAME_MAX];
    bool    is_utf8;
    size_t  n = stored_name(e, (char *)header + LOCAL_SIZE, &is_utf8);

    put32(header, LOCAL_SIGNATURE);
    common_fields(header + 4, e, is_utf8, n);

    return w->write(w->context, e->local, header, LOCAL_SIZE + n) ? PKG_ZIP_OK : PKG_ZIP_IO_ERROR;
}

pkg_zip_status pkg_zip_add(pkg_zip_writer *w, const char *name, uint8_t attributes, const pkg_zip_time *time,
                           pkg_zip_source source, void *context)
{
    if(w->count == 0xFFFF) return PKG_ZIP_UNSUPPORTED;

    if(w->count == w->capacity)
    {
        uint32_t       capacity = w->capacity ? w->capacity * 2 : 64;
        pkg_zip_entry *bigger   = realloc(w->entries, capacity * sizeof(pkg_zip_entry));

        if(!bigger) return PKG_ZIP_NO_MEMORY;

        w->entries  = bigger;
        w->capacity = capacity;
    }

    pkg_zip_entry *e = &w->entries[w->count];

    memset(e, 0, sizeof(*e));

    if(strlen(name) + 2 >= PKG_ZIP_NAME_MAX || !take_name(e->name, (const uint8_t *)name, strlen(name), true))
        return PKG_ZIP_CORRUPT;

    e->directory  = source == NULL;
    e->attributes = (uint8_t)(attributes | (e->directory ? 0x10 : 0));
    e->time       = *time;
    e->local      = w->at;
    e->method     = e->directory ? PKG_ZIP_STORED : PKG_ZIP_ZSTD;

    char     stored[PKG_ZIP_NAME_MAX];
    bool     is_utf8;
    size_t   name_length = stored_name(e, stored, &is_utf8);
    // The data goes after the header, which is written again with the sizes and checksum once they are known.
    uint64_t at          = w->at + LOCAL_SIZE + name_length;

    if(!e->directory)
    {
        ZSTD_CCtx     *cctx   = ZSTD_createCCtx();
        pkg_zip_status status = cctx ? PKG_ZIP_OK : PKG_ZIP_NO_MEMORY;
        bool           last   = false;

        // Each frame ends with its checksum, which decoders check besides the CRC-32.
        if(cctx)
        {
            ZSTD_CCtx_setParameter(cctx, ZSTD_c_compressionLevel, w->level);
            ZSTD_CCtx_setParameter(cctx, ZSTD_c_checksumFlag, 1);
        }

        while(status == PKG_ZIP_OK && !last)
        {
            size_t got;

            if(!source(context, w->in, CHUNK, &got))
            {
                status = PKG_ZIP_IO_ERROR;
                break;
            }

            last     = got == 0;
            e->crc32 = base_crc32(e->crc32, w->in, got);
            e->size += got;

            ZSTD_inBuffer input = {w->in, got, 0};
            bool          more  = true;

            while(status == PKG_ZIP_OK && more)
            {
                ZSTD_outBuffer output = {w->out, ZSTD_CStreamOutSize(), 0};
                size_t         left = ZSTD_compressStream2(cctx, &output, &input, last ? ZSTD_e_end : ZSTD_e_continue);

                if(ZSTD_isError(left))
                    status = PKG_ZIP_CORRUPT;
                else if(output.pos && !w->write(w->context, at + e->compressed, w->out, output.pos))
                    status = PKG_ZIP_IO_ERROR;

                e->compressed += output.pos;
                more = last ? left != 0 : input.pos < input.size;
            }
        }

        ZSTD_freeCCtx(cctx);

        // libarchive, which bsdtar is, decompresses into 128 KiB, and takes a frame that ends as it fills, as a file of
        // a multiple of that size does, for one cut short. An empty skippable frame after it, which decoders pass
        // over, leaves it input for one more call, which ends the entry. Sizes of a multiple of 4 KiB get it, for
        // readers with other buffers.
        static const uint8_t skippable[8] = {0x50, 0x2A, 0x4D, 0x18, 0, 0, 0, 0};

        if(status == PKG_ZIP_OK && e->size && e->size % 4096 == 0)
        {
            if(!w->write(w->context, at + e->compressed, skippable, sizeof(skippable))) status = PKG_ZIP_IO_ERROR;

            e->compressed += sizeof(skippable);
        }

        if(status != PKG_ZIP_OK) return status;

        if(e->size > 0xFFFFFFFEu || e->compressed > 0xFFFFFFFEu) return PKG_ZIP_UNSUPPORTED;

        // An empty file is kept stored, which every archiver reads.
        if(!e->size)
        {
            e->method     = PKG_ZIP_STORED;
            e->compressed = 0;
        }
    }

    pkg_zip_status status = write_local(w, e);

    if(status != PKG_ZIP_OK) return status;

    w->at = at + e->compressed;

    if(w->at > 0xFFFFFFFEu) return PKG_ZIP_UNSUPPORTED;

    w->count++;
    return PKG_ZIP_OK;
}

pkg_zip_status pkg_zip_finish(pkg_zip_writer *w, uint64_t *size)
{
    uint64_t       start = w->at, at = w->at;
    pkg_zip_status status = PKG_ZIP_OK;

    for(uint32_t i = 0; i < w->count && status == PKG_ZIP_OK; i++)
    {
        const pkg_zip_entry *e = &w->entries[i];
        uint8_t              header[CENTRAL_SIZE + PKG_ZIP_NAME_MAX];
        bool                 is_utf8;
        size_t               n = stored_name(e, (char *)header + CENTRAL_SIZE, &is_utf8);

        put32(header, CENTRAL_SIGNATURE);
        put16(header + 4, MADE_BY_DOS);
        common_fields(header + 6, e, is_utf8, n);
        put16(header + 32, 0);  // Comment.
        put16(header + 34, 0);  // Disk.
        put16(header + 36, 0);  // Internal attributes.
        put32(header + 38, e->attributes);
        put32(header + 42, (uint32_t)e->local);

        if(!w->write(w->context, at, header, CENTRAL_SIZE + n)) status = PKG_ZIP_IO_ERROR;

        at += CENTRAL_SIZE + n;
    }

    uint8_t end[END_SIZE] = {0};

    put32(end, END_SIGNATURE);
    put16(end + 8, w->count);
    put16(end + 10, w->count);
    put32(end + 12, (uint32_t)(at - start));
    put32(end + 16, (uint32_t)start);

    if(status == PKG_ZIP_OK && at > 0xFFFFFFFEu) status = PKG_ZIP_UNSUPPORTED;

    if(status == PKG_ZIP_OK && !w->write(w->context, at, end, END_SIZE)) status = PKG_ZIP_IO_ERROR;

    if(size) *size = at + END_SIZE;

    pkg_zip_abandon(w);
    return status;
}

// ----- gzip

char *pkg_gunzip(const void *data, size_t size, size_t most, size_t *out_size)
{
    z_stream z;
    size_t   capacity = size * 4 + 256, length = 0;
    char    *out    = malloc(capacity + 1);
    int      result = Z_OK;

    if(!out) return NULL;

    memset(&z, 0, sizeof(z));

    // 16 above the window's bits: gzip's header and trailer, its CRC-32 and length checked.
    if(inflateInit2(&z, 16 + MAX_WBITS) != Z_OK)
    {
        free(out);
        return NULL;
    }

    z.next_in  = (Bytef *)data;
    z.avail_in = (uInt)size;

    while(result == Z_OK)
    {
        if(length == capacity)
        {
            char *bigger = capacity < most ? realloc(out, (capacity *= 2) + 1) : NULL;

            if(!bigger) break;

            out = bigger;
        }

        z.next_out  = (Bytef *)out + length;
        z.avail_out = (uInt)(capacity - length);
        result      = inflate(&z, Z_NO_FLUSH);
        length      = capacity - z.avail_out;

        // Out of input before its end: it is cut short.
        if(result == Z_BUF_ERROR || (result == Z_OK && !z.avail_in && z.avail_out)) result = Z_DATA_ERROR;
    }

    inflateEnd(&z);

    if(result != Z_STREAM_END || length > most)
    {
        free(out);
        return NULL;
    }

    out[length] = '\0';

    if(out_size) *out_size = length;

    return out;
}