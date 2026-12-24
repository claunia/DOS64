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
 * @file xdr.c
 * @brief XDR's writer and reader (RFC 4506).
 */

#include "xdr.h"
#include <base/string.h>

void xdr_writer_init(xdr_writer *w, void *data, size_t size) { *w = (xdr_writer){data, size, 0, false}; }

void xdr_reader_init(xdr_reader *r, const void *data, size_t size) { *r = (xdr_reader){data, size, 0, false}; }

uint8_t *xdr_put_space(xdr_writer *w, size_t length)
{
    size_t padded = xdr_padded(length);

    if(w->failed || padded < length || padded > w->size - w->at)
    {
        w->failed = true;
        return NULL;
    }

    uint8_t *p = w->data + w->at;

    base_memset(p + length, 0, padded - length);
    w->at += padded;
    return p;
}

void xdr_put_u32(xdr_writer *w, uint32_t value)
{
    uint8_t *p = xdr_put_space(w, 4);

    if(!p) return;

    p[0] = (uint8_t)(value >> 24);
    p[1] = (uint8_t)(value >> 16);
    p[2] = (uint8_t)(value >> 8);
    p[3] = (uint8_t)value;
}

void xdr_put_i32(xdr_writer *w, int32_t value) { xdr_put_u32(w, (uint32_t)value); }

void xdr_put_u64(xdr_writer *w, uint64_t value)
{
    xdr_put_u32(w, (uint32_t)(value >> 32));
    xdr_put_u32(w, (uint32_t)value);
}

void xdr_put_bool(xdr_writer *w, bool value) { xdr_put_u32(w, value ? 1 : 0); }

void xdr_put_fixed(xdr_writer *w, const void *data, size_t length)
{
    uint8_t *p = xdr_put_space(w, length);

    if(p && length) base_memcpy(p, data, length);
}

void xdr_put_opaque(xdr_writer *w, const void *data, size_t length)
{
    if(length > UINT32_MAX)
    {
        w->failed = true;
        return;
    }

    xdr_put_u32(w, (uint32_t)length);
    xdr_put_fixed(w, data, length);
}

void xdr_put_string(xdr_writer *w, const char *text) { xdr_put_opaque(w, text, base_strlen(text)); }

/** The next @p length bytes and their padding, taken: NULL when they are not all there. */
static const uint8_t *take(xdr_reader *r, size_t length)
{
    size_t padded = xdr_padded(length);

    if(r->failed || padded < length || padded > r->size - r->at)
    {
        r->failed = true;
        return NULL;
    }

    const uint8_t *p = r->data + r->at;

    r->at += padded;
    return p;
}

uint32_t xdr_get_u32(xdr_reader *r)
{
    const uint8_t *p = take(r, 4);

    return p ? (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3] : 0;
}

int32_t xdr_get_i32(xdr_reader *r) { return (int32_t)xdr_get_u32(r); }

uint64_t xdr_get_u64(xdr_reader *r)
{
    uint64_t high = xdr_get_u32(r);

    return high << 32 | xdr_get_u32(r);
}

bool xdr_get_bool(xdr_reader *r)
{
    uint32_t value = xdr_get_u32(r);

    if(value > 1) r->failed = true;

    return value == 1 && !r->failed;
}

void xdr_get_fixed(xdr_reader *r, void *data, size_t length)
{
    const uint8_t *p = take(r, length);

    if(p && length)
        base_memcpy(data, p, length);
    else if(length)
        base_memset(data, 0, length);
}

const uint8_t *xdr_get_opaque(xdr_reader *r, size_t max, size_t *length)
{
    uint32_t       count = xdr_get_u32(r);
    const uint8_t *p     = NULL;

    if(!r->failed && count > max)
        r->failed = true;
    else
        p = take(r, count);

    *length = p ? count : 0;
    return p;
}

void xdr_get_string(xdr_reader *r, char *text, size_t size)
{
    size_t         length = 0;
    const uint8_t *p      = size ? xdr_get_opaque(r, size - 1, &length) : NULL;

    if(!size)
    {
        r->failed = true;
        return;
    }

    if(p && length && base_memchr(p, 0, length)) r->failed = true;

    if(!p || r->failed) length = 0;

    if(length) base_memcpy(text, p, length);

    text[length] = '\0';
}

void xdr_skip(xdr_reader *r, size_t length) { take(r, length); }