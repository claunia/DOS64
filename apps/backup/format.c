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
 * @file format.c
 * @brief CONTROL.nnn in MS-DOS's format, which RESTORE reads, and in DOS64's, which BACKUP writes (D180).
 *
 * A CONTROL file starts with a 139-byte header: its length, an 8-byte signature ("BACKUP  " for MS-DOS's, "DOS64BK "
 * for DOS64's), the diskette's number, and at its end 0xFF on the last diskette. Then each directory's block follows
 * with its files' blocks after it, each directory block giving the number of files and where the next directory's
 * block is, 0xFFFFFFFF (or its 64-bit form) after the last.
 *
 * MS-DOS's blocks have fixed sizes: a directory's is 70 bytes (its length, a 63-byte path without the drive, the
 * number of files and the next block's offset), a file's 34 (its length, a 12-byte 8.3 name, the flags, the whole
 * file's size, the part's number, its offset in BACKUP.nnn and its size, the attributes, time and date). DOS64's start
 * with a 16-bit length and a kind, 'D' or 'F', and hold 64-bit sizes and offsets, a 32-bit part number, and UTF-8
 * names: a directory's path, a file's 8.3 name and its long one. All numbers are little-endian.
 */

#include <stdlib.h>
#include <string.h>

#include "format.h"

#define MSDOS_DIRECTORY 70
#define MSDOS_FILE      34
#define MSDOS_PATH      63
#define MSDOS_NAME      12
#define LAST_DIRECTORY  0xFFFFFFFFu

static const char msdos_signature[8] = {'B', 'A', 'C', 'K', 'U', 'P', ' ', ' '};
static const char dos64_signature[8] = {'D', 'O', 'S', '6', '4', 'B', 'K', ' '};

#define DOS64_VERSION 1  ///< In the header's first reserved byte.

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    for(int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}

static void put64(uint8_t *p, uint64_t v)
{
    put32(p, (uint32_t)v);
    put32(p + 4, (uint32_t)(v >> 32));
}

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static uint64_t get64(const uint8_t *p) { return get32(p) | (uint64_t)get32(p + 4) << 32; }

void bk_write_header(uint8_t out[BK_HEADER], bk_format format, uint8_t sequence, bool last)
{
    memset(out, 0, BK_HEADER);
    out[0] = BK_HEADER;
    memcpy(out + 1, format == BK_DOS64 ? dos64_signature : msdos_signature, 8);
    out[9] = sequence;

    if(format == BK_DOS64) out[10] = DOS64_VERSION;

    out[BK_HEADER - 1] = last ? 0xFF : 0x00;
}

bool bk_read_header(const uint8_t *in, size_t length, bk_header *header)
{
    if(length < BK_HEADER || in[0] != BK_HEADER) return false;

    if(!memcmp(in + 1, msdos_signature, 8))
        header->format = BK_MSDOS;
    else if(!memcmp(in + 1, dos64_signature, 8) && in[10] == DOS64_VERSION)
        header->format = BK_DOS64;
    else
        return false;

    header->sequence = in[9];
    header->last     = in[BK_HEADER - 1] == 0xFF;
    return true;
}

/// Writing.

/** Room for @p more bytes at the end: a pointer to them, zeroed, or NULL when memory is short. */
static uint8_t *grow(bk_control *c, size_t more)
{
    if(c->length + more > c->capacity)
    {
        size_t   capacity = c->capacity * 2 > c->length + more ? c->capacity * 2 : c->length + more + 4096;
        uint8_t *data     = realloc(c->data, capacity);

        if(!data) return NULL;

        c->data     = data;
        c->capacity = capacity;
    }

    uint8_t *at = c->data + c->length;

    memset(at, 0, more);
    c->length += more;
    return at;
}

bool bk_control_start(bk_control *c, bk_format format, uint8_t sequence)
{
    memset(c, 0, sizeof(*c));
    c->format = format;

    uint8_t *header = grow(c, BK_HEADER);

    if(!header) return false;

    bk_write_header(header, format, sequence, false);
    return true;
}

/** Ends the current directory's block: its number of files, and its link to the block at @p next. */
static void close_directory(bk_control *c, uint64_t next)
{
    if(!c->directory) return;

    uint8_t *block = c->data + c->directory;

    if(c->format == BK_MSDOS)
    {
        put16(block + 64, (uint16_t)c->entries);
        put32(block + 66, next > LAST_DIRECTORY ? LAST_DIRECTORY : (uint32_t)next);
    }
    else
    {
        put32(block + 4, c->entries);
        put64(block + 8, next);
    }
}

static bool open_directory(bk_control *c, const char *path)
{
    size_t   n     = strlen(path);
    size_t   start = c->length;
    uint8_t *block;

    if(c->format == BK_MSDOS)
    {
        if(n > MSDOS_PATH || !(block = grow(c, MSDOS_DIRECTORY))) return false;

        block[0] = MSDOS_DIRECTORY;
        memcpy(block + 1, path, n);
    }
    else
    {
        if(n >= BK_PATH_MAX || !(block = grow(c, 18 + n))) return false;

        put16(block, (uint16_t)(18 + n));
        block[2] = 'D';
        put16(block + 16, (uint16_t)n);
        memcpy(block + 18, path, n);
    }

    // The block before it links to it; the new one is last until another follows.
    close_directory(c, start);
    c->directory = start;
    c->entries   = 0;
    close_directory(c, c->format == BK_MSDOS ? LAST_DIRECTORY : UINT64_MAX);
    strncpy(c->path, path, sizeof(c->path) - 1);
    return true;
}

bool bk_control_add(bk_control *c, const bk_file *f)
{
    if((!c->directory || strcmp(c->path, f->directory)) && !open_directory(c, f->directory)) return false;

    uint8_t *block;

    if(c->format == BK_MSDOS)
    {
        size_t n = strlen(f->short_name);

        if(!n || n > MSDOS_NAME || f->size > UINT32_MAX || f->offset > UINT32_MAX || f->part_size > UINT32_MAX ||
           f->part > UINT16_MAX || !(block = grow(c, MSDOS_FILE)))
            return false;

        block[0] = MSDOS_FILE;
        memcpy(block + 1, f->short_name, n);
        block[13] = f->flags;
        put32(block + 14, (uint32_t)f->size);
        put16(block + 18, (uint16_t)f->part);
        put32(block + 20, (uint32_t)f->offset);
        put32(block + 24, (uint32_t)f->part_size);
        put16(block + 28, f->attributes);
        put16(block + 30, f->time);
        put16(block + 32, f->date);
    }
    else
    {
        size_t s = strlen(f->short_name), n = strlen(f->name), size = 39 + s + 2 + n;

        if(s >= BK_SHORT_MAX || n >= BK_NAME_MAX || !(block = grow(c, size))) return false;

        put16(block, (uint16_t)size);
        block[2] = 'F';
        block[3] = f->flags;
        put32(block + 4, f->part);
        put64(block + 8, f->size);
        put64(block + 16, f->offset);
        put64(block + 24, f->part_size);
        put16(block + 32, f->attributes);
        put16(block + 34, f->time);
        put16(block + 36, f->date);
        block[38] = (uint8_t)s;
        memcpy(block + 39, f->short_name, s);
        put16(block + 39 + s, (uint16_t)n);
        memcpy(block + 41 + s, f->name, n);
    }

    c->entries++;
    close_directory(c, c->format == BK_MSDOS ? LAST_DIRECTORY : UINT64_MAX);
    return true;
}

void bk_control_finish(bk_control *c, bool last)
{
    close_directory(c, c->format == BK_MSDOS ? LAST_DIRECTORY : UINT64_MAX);

    if(c->length >= BK_HEADER) c->data[BK_HEADER - 1] = last ? 0xFF : 0x00;
}

void bk_control_free(bk_control *c)
{
    free(c->data);
    memset(c, 0, sizeof(*c));
}

/// Reading.

/** A text field of @p length bytes, ended by a zero or by its length, into @p out. */
static void text(const uint8_t *in, size_t length, char *out, size_t size)
{
    size_t n = 0;

    while(n < length && in[n] && n + 1 < size) n++;

    memcpy(out, in, n);
    out[n] = '\0';
}

bool bk_control_read(const uint8_t *in, size_t length, bk_header *header,
                     bool (*visit)(void *context, const bk_file *file), void *context)
{
    if(!bk_read_header(in, length, header)) return false;

    bk_file f;
    size_t  at = BK_HEADER;

    memset(&f, 0, sizeof(f));

    // Each directory's block, then its files'; the last directory's link ends the file.
    while(at < length)
    {
        uint32_t entries;
        uint64_t next;

        if(header->format == BK_MSDOS)
        {
            if(at + MSDOS_DIRECTORY > length || in[at] != MSDOS_DIRECTORY) return false;

            text(in + at + 1, MSDOS_PATH, f.directory, sizeof(f.directory));
            entries = get16(in + at + 64);
            next    = get32(in + at + 66);
            at += MSDOS_DIRECTORY;
        }
        else
        {
            uint16_t size = at + 18 <= length ? get16(in + at) : 0;
            uint16_t n    = size ? get16(in + at + 16) : 0;

            if(size < 18 || at + size > length || in[at + 2] != 'D' || 18u + n > size || n >= BK_PATH_MAX) return false;

            entries = get32(in + at + 4);
            next    = get64(in + at + 8);
            memcpy(f.directory, in + at + 18, n);
            f.directory[n] = '\0';
            at += size;
        }

        for(uint32_t e = 0; e < entries; e++)
        {
            if(header->format == BK_MSDOS)
            {
                if(at + MSDOS_FILE > length || in[at] != MSDOS_FILE) return false;

                text(in + at + 1, MSDOS_NAME, f.short_name, sizeof(f.short_name));
                strcpy(f.name, f.short_name);
                f.flags      = in[at + 13];
                f.size       = get32(in + at + 14);
                f.part       = get16(in + at + 18);
                f.offset     = get32(in + at + 20);
                f.part_size  = get32(in + at + 24);
                f.attributes = get16(in + at + 28);
                f.time       = get16(in + at + 30);
                f.date       = get16(in + at + 32);
                at += MSDOS_FILE;
            }
            else
            {
                uint16_t size = at + 41 <= length ? get16(in + at) : 0;

                if(size < 41 || at + size > length || in[at + 2] != 'F') return false;

                uint8_t s = in[at + 38];

                if(s >= BK_SHORT_MAX || 41u + s > size) return false;

                uint16_t n = get16(in + at + 39 + s);

                if(n >= BK_NAME_MAX || 41u + s + n > size) return false;

                f.flags      = in[at + 3];
                f.part       = get32(in + at + 4);
                f.size       = get64(in + at + 8);
                f.offset     = get64(in + at + 16);
                f.part_size  = get64(in + at + 24);
                f.attributes = get16(in + at + 32);
                f.time       = get16(in + at + 34);
                f.date       = get16(in + at + 36);
                memcpy(f.short_name, in + at + 39, s);
                f.short_name[s] = '\0';
                memcpy(f.name, in + at + 41 + s, n);
                f.name[n] = '\0';
                at += size;
            }

            if(!visit(context, &f)) return true;
        }

        // The next directory's block is where the link says, or nowhere after the last.
        if(header->format == BK_MSDOS ? next == LAST_DIRECTORY : next == UINT64_MAX) return true;

        if(next < at || next > length) return false;

        at = (size_t)next;
    }

    return true;
}