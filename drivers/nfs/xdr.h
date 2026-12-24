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
 * @file xdr.h
 * @brief XDR, the External Data Representation of RFC 4506, as ONC RPC and NFS encode their messages (D397).
 *
 * Every item takes a multiple of four bytes, most significant byte first; opaque data and strings are padded with
 * zeros to the next multiple of four, and those of variable length are led by their length. A writer fills a buffer
 * and a reader walks one; both are sticky on errors: once a writer runs out of room or a reader out of data, or a
 * reader meets a length larger than its caller allows, every later call does nothing, and the caller checks once at
 * the end. Freestanding, for NFS.IFS and the host's tests.
 */

#ifndef DOS64_NFS_XDR_H
#define DOS64_NFS_XDR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Encodes into @c data, of @c size bytes, at @c at; @c failed once something did not fit. */
    typedef struct
    {
        uint8_t *data;
        size_t   size, at;
        bool     failed;
    } xdr_writer;

    /** Decodes @c data, of @c size bytes, from @c at; @c failed once something was missing or too large. */
    typedef struct
    {
        const uint8_t *data;
        size_t         size, at;
        bool           failed;
    } xdr_reader;

    /** Bytes an opaque or string of @p length takes, padding included but not its length. */
    static inline size_t xdr_padded(size_t length) { return (length + 3) & ~(size_t)3; }

    void xdr_writer_init(xdr_writer *w, void *data, size_t size);
    void xdr_reader_init(xdr_reader *r, const void *data, size_t size);

    void xdr_put_u32(xdr_writer *w, uint32_t value);
    void xdr_put_i32(xdr_writer *w, int32_t value);
    void xdr_put_u64(xdr_writer *w, uint64_t value);  ///< An unsigned hyper.
    void xdr_put_bool(xdr_writer *w, bool value);

    /** Fixed-length opaque data, padded. */
    void xdr_put_fixed(xdr_writer *w, const void *data, size_t length);

    /** Variable-length opaque data: its length, then the bytes, padded. */
    void xdr_put_opaque(xdr_writer *w, const void *data, size_t length);

    /** A string, as variable-length opaque data of its bytes without the NUL. */
    void xdr_put_string(xdr_writer *w, const char *text);

    /** Room for @p length bytes, padded with zeros, for the caller to fill: NULL when they do not fit. */
    uint8_t *xdr_put_space(xdr_writer *w, size_t length);

    uint32_t xdr_get_u32(xdr_reader *r);
    int32_t  xdr_get_i32(xdr_reader *r);
    uint64_t xdr_get_u64(xdr_reader *r);

    /** A boolean: 0 or 1, anything else failing the reader. */
    bool xdr_get_bool(xdr_reader *r);

    /** Fixed-length opaque data into @p data. */
    void xdr_get_fixed(xdr_reader *r, void *data, size_t length);

    /**
     * Variable-length opaque data of at most @p max bytes: a pointer to its bytes in the reader's buffer, its length in
     * @p length; NULL, with @p *length 0, when it fails. A length of 0 gives a pointer that may not be read.
     */
    const uint8_t *xdr_get_opaque(xdr_reader *r, size_t max, size_t *length);

    /**
     * A string into @p text, of @p size bytes with its NUL: fails when it is longer than @p size - 1 or holds a NUL.
     * @p text is empty when it fails.
     */
    void xdr_get_string(xdr_reader *r, char *text, size_t size);

    /** Skips @p length bytes and their padding. */
    void xdr_skip(xdr_reader *r, size_t length);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NFS_XDR_H