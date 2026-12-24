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
 * @file compat.c
 * @brief The parts of GRUB that its btrfs driver calls, written for DOS64: errors, memory, strings, CRC32C, zlib.
 *
 * Memory comes from btrfs_allocate(), each block led by its size so that grub_realloc() can copy it. zlib's streams
 * are inflated with DOS64's own zlib, as GRUB's gzio does: the zlib header checked, @p offset bytes skipped, then as
 * many as asked for given.
 */

#include "grub_compat.h"
#include "reader.h"

#include <zlib.h>

grub_err_t                grub_errno;
grub_raid6_recover_func_t grub_raid6_recover_func;

grub_err_t grub_error(grub_err_t error, const char *format, ...)
{
    (void)format;
    grub_errno = error;
    return error;
}

void grub_print_error(void) {}

// Each block is led by its size, in a header of 16 bytes so that the block keeps the alignment of btrfs_allocate().
#define HEADER 16

void *grub_malloc(grub_size_t size)
{
    if(size > SIZE_MAX - HEADER)
    {
        grub_error(GRUB_ERR_OUT_OF_MEMORY, "out of memory");
        return NULL;
    }

    uint8_t *block = btrfs_allocate(size + HEADER);

    if(block == NULL)
    {
        grub_error(GRUB_ERR_OUT_OF_MEMORY, "out of memory");
        return NULL;
    }

    __builtin_memcpy(block, &size, sizeof(size));
    return block + HEADER;
}

void *grub_zalloc(grub_size_t size)
{
    void *block = grub_malloc(size);
    if(block != NULL) __builtin_memset(block, 0, size);
    return block;
}

void *grub_calloc(grub_size_t count, grub_size_t size)
{
    grub_size_t total;

    if(__builtin_mul_overflow(count, size, &total))
    {
        grub_error(GRUB_ERR_OUT_OF_MEMORY, "out of memory");
        return NULL;
    }

    return grub_zalloc(total);
}

void *grub_realloc(void *pointer, grub_size_t size)
{
    if(pointer == NULL) return grub_malloc(size);

    grub_size_t old;
    __builtin_memcpy(&old, (uint8_t *)pointer - HEADER, sizeof(old));

    void *block = grub_malloc(size);
    if(block == NULL) return NULL;

    __builtin_memcpy(block, pointer, old < size ? old : size);
    grub_free(pointer);
    return block;
}

void grub_free(void *pointer)
{
    if(pointer != NULL) btrfs_free((uint8_t *)pointer - HEADER);
}

grub_size_t grub_strlen(const char *string)
{
    grub_size_t length = 0;
    while(string[length]) length++;
    return length;
}

char *grub_strchr(const char *string, int c)
{
    for(;; string++)
    {
        if(*string == (char)c) return (char *)string;
        if(*string == 0) return NULL;
    }
}

char *grub_strndup(const char *string, grub_size_t length)
{
    grub_size_t n = 0;
    while(n < length && string[n]) n++;

    char *copy = grub_malloc(n + 1);
    if(copy == NULL) return NULL;

    __builtin_memcpy(copy, string, n);
    copy[n] = 0;
    return copy;
}

char *grub_strdup(const char *string) { return grub_strndup(string, grub_strlen(string)); }

char *grub_xasprintf(const char *format, ...)
{
    (void)format;
    grub_error(GRUB_ERR_NOT_IMPLEMENTED_YET, "no formatting");
    return NULL;
}

// CRC32C (Castagnoli), reflected, as btrfs hashes names with: the caller's CRC is complemented before and after.
grub_uint32_t grub_getcrc32c(grub_uint32_t crc, const void *buffer, int size)
{
    const uint8_t *data = buffer;

    crc = ~crc;

    for(int i = 0; i < size; i++)
    {
        crc ^= data[i];
        for(int bit = 0; bit < 8; bit++) crc = (crc >> 1) ^ (0x82F63B78u & (0u - (crc & 1)));
    }

    return ~crc;
}

void grub_crypto_xor(void *out, const void *in1, const void *in2, grub_size_t size)
{
    uint8_t       *o = out;
    const uint8_t *a = in1;
    const uint8_t *b = in2;

    for(grub_size_t i = 0; i < size; i++) o[i] = a[i] ^ b[i];
}

static voidpf zlib_allocate(voidpf opaque, uInt items, uInt size)
{
    (void)opaque;
    return grub_calloc(items, size);
}

static void zlib_free(voidpf opaque, voidpf address)
{
    (void)opaque;
    grub_free(address);
}

grub_ssize_t grub_zlib_decompress(char *input, grub_size_t input_size, grub_off_t offset, char *output,
                                  grub_size_t output_size)
{
    enum
    {
        SKIP = 4096
    };

    z_stream stream;
    __builtin_memset(&stream, 0, sizeof(stream));
    stream.zalloc   = zlib_allocate;
    stream.zfree    = zlib_free;
    stream.next_in  = (Bytef *)input;
    stream.avail_in = input_size > UINT32_MAX ? UINT32_MAX : (uInt)input_size;

    if(inflateInit(&stream) != Z_OK)
    {
        grub_error(GRUB_ERR_OUT_OF_MEMORY, "out of memory");
        return -1;
    }

    char        *skip   = offset ? grub_malloc(SKIP) : NULL;
    grub_ssize_t result = -1;
    int          status = Z_OK;

    if(offset && skip == NULL) goto done;

    // The bytes before the offset are inflated into a scratch buffer and dropped.
    while(offset && status == Z_OK)
    {
        grub_size_t chunk = offset < SKIP ? (grub_size_t)offset : SKIP;
        stream.next_out   = (Bytef *)skip;
        stream.avail_out  = (uInt)chunk;
        status            = inflate(&stream, Z_NO_FLUSH);
        offset -= chunk - stream.avail_out;
        if(status == Z_BUF_ERROR) break;
    }

    if(offset)
    {
        grub_error(GRUB_ERR_BAD_COMPRESSED_DATA, "premature end of compressed");
        goto done;
    }

    grub_size_t given = 0;

    while(given < output_size && status == Z_OK)
    {
        grub_size_t chunk = output_size - given > UINT32_MAX ? UINT32_MAX : output_size - given;
        stream.next_out   = (Bytef *)output + given;
        stream.avail_out  = (uInt)chunk;
        status            = inflate(&stream, Z_NO_FLUSH);
        given += chunk - stream.avail_out;
        if(status == Z_BUF_ERROR) break;
    }

    if(status == Z_OK || status == Z_STREAM_END || status == Z_BUF_ERROR)
        result = (grub_ssize_t)given;
    else
        grub_error(GRUB_ERR_BAD_COMPRESSED_DATA, "invalid compressed data");

done:
    grub_free(skip);
    inflateEnd(&stream);
    return result;
}

grub_err_t grub_diskfilter_read_node(const struct grub_diskfilter_node *node, grub_disk_addr_t sector, grub_size_t size,
                                     char *buf)
{
    (void)node;
    (void)sector;
    (void)size;
    (void)buf;
    return grub_error(GRUB_ERR_READ_ERROR, "no disk filters");
}