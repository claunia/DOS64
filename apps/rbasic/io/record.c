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
 * @file record.c
 * @brief FIELD, GET and PUT: RANDOM files' records and buffer, and BINARY files' bytes, as QBasic 1.1 reads and
 *        writes them.
 *
 * Measured on QBasic: GET past the end of a file reads zeros and makes EOF true; PUT of a variable writes its bytes
 * alone, not a whole record; a variable-length string goes into a record after its length in two bytes, and into a
 * BINARY file without it; GET and PUT of a variable are FIELD statement active while FIELD maps the buffer.
 */

#include "io/internal.h"

#include <stdlib.h>
#include <string.h>

int rbio_field(rbio *io, int number, uint32_t offset, int width, rbrt_str *var)
{
    rbio_file *f;
    int        err = rbio_get_file(io, number, &f);
    if(err) return err;
    if(f->mode != RBIO_RANDOM) return RB_ERR_BAD_FILE_MODE;
    if(width < 0) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if((uint64_t)offset + (uint64_t)width > f->reclen) return RB_ERR_FIELD_OVERFLOW;
    size_t i = 0;
    while(i < f->nfields && f->fields[i] != var) i++;
    if(i == f->nfields)
    {
        if(f->nfields == f->fields_size)
        {
            size_t     size = f->fields_size ? f->fields_size * 2 : 8;
            rbrt_str **v    = realloc(f->fields, size * sizeof(*v));
            if(v == NULL) return RB_ERR_OUT_OF_MEMORY;
            f->fields      = v;
            f->fields_size = size;
        }
        f->fields[f->nfields++] = var;
    }
    rbrt_str_free(io->heap, var);
    var->data = f->buffer + offset;
    var->len  = (uint16_t)width;
    return RB_OK;
}

/** Whether FIELD maps any variable on the buffer still. */
static bool fielded(const rbio_file *f)
{
    for(size_t i = 0; i < f->nfields; i++)
        if(f->fields[i]->data != NULL && f->fields[i]->data >= f->buffer && f->fields[i]->data < f->buffer + f->reclen)
            return true;
    return false;
}

static int random_file(rbio *io, int number, rbio_file **f)
{
    int err = rbio_get_file(io, number, f);
    if(err) return err;
    if((*f)->mode != RBIO_RANDOM && (*f)->mode != RBIO_BINARY) return RB_ERR_BAD_FILE_MODE;
    return RB_OK;
}

/** The record GET or PUT works on, and the next one after it. */
static int record_of(rbio_file *f, rb_long record, uint64_t *pos)
{
    if(record == RBIO_NONE) record = (rb_long)f->next;
    if(record < 1) return RB_ERR_BAD_RECORD_NUMBER;
    f->next = (uint32_t)record + 1;
    *pos    = (uint64_t)(record - 1) * f->reclen;
    return RB_OK;
}

/** Reads bytes at a position for GET, zeros past the end of the file. */
static int get_bytes(rbio *io, rbio_file *f, uint64_t pos, uint8_t *buf, size_t len, size_t *got)
{
    *got = 0;
    if(!(f->access & RBIO_ACCESS_READ)) return RB_ERR_PATH_FILE_ACCESS;
    if(f->device == RBIO_DEV_COM)
    {
        int err = io->host->com_read(io->ctx, f->handle, buf, len, got);
        if(err) return err;
    }
    else if(f->device == RBIO_DEV_FILE)
    {
        int err = rbio_read_at(io, f, pos, buf, len, got);
        if(err) return err;
    }
    memset(buf + *got, 0, len - *got);
    f->short_read = *got < len;
    return RB_OK;
}

static int put_bytes(rbio *io, rbio_file *f, uint64_t pos, const uint8_t *buf, size_t len)
{
    if(!(f->access & RBIO_ACCESS_WRITE)) return RB_ERR_PATH_FILE_ACCESS;
    f->short_read = false;
    if(f->device != RBIO_DEV_FILE)
    {
        f->column = 0;
        return rbio_out(io, f, buf, len);
    }
    return rbio_write_at(io, f, pos, buf, len);
}

int rbio_get_record(rbio *io, int number, rb_long record)
{
    rbio_file *f;
    int        err = random_file(io, number, &f);
    if(err) return err;
    if(f->mode == RBIO_BINARY) return RB_ERR_VARIABLE_REQUIRED;
    uint64_t pos;
    err = record_of(f, record, &pos);
    if(err) return err;
    size_t got;
    f->buffer_pos = 0;
    return get_bytes(io, f, pos, f->buffer, f->reclen, &got);
}

int rbio_put_record(rbio *io, int number, rb_long record)
{
    rbio_file *f;
    int        err = random_file(io, number, &f);
    if(err) return err;
    if(f->mode == RBIO_BINARY) return RB_ERR_VARIABLE_REQUIRED;
    if(f->device == RBIO_DEV_SCRN && f->mode != RBIO_RANDOM) return RB_ERR_BAD_FILE_MODE;
    uint64_t pos;
    err = record_of(f, record, &pos);
    if(err) return err;
    f->buffer_pos = 0;
    return put_bytes(io, f, pos, f->buffer, f->reclen);
}

/** Where GET and PUT of a variable work: a record of a RANDOM file, or a byte of a BINARY one. */
static int place(rbio_file *f, rb_long position, size_t len, uint64_t *pos)
{
    if(f->mode == RBIO_BINARY)
    {
        if(position != RBIO_NONE)
        {
            if(position < 1) return RB_ERR_BAD_RECORD_NUMBER;
            f->pos = (uint64_t)position - 1;
        }
        *pos = f->pos;
        return RB_OK;
    }
    if(len > f->reclen) return RB_ERR_BAD_RECORD_LENGTH;
    if(fielded(f)) return RB_ERR_FIELD_STATEMENT_ACTIVE;
    return record_of(f, position, pos);
}

int rbio_get_data(rbio *io, int number, rb_long position, void *data, size_t len)
{
    rbio_file *f;
    int        err = random_file(io, number, &f);
    if(err) return err;
    uint64_t pos;
    err = place(f, position, len, &pos);
    if(err) return err;
    size_t got;
    err = get_bytes(io, f, pos, data, len, &got);
    if(f->mode == RBIO_BINARY) f->pos += got;
    return err;
}

int rbio_put_data(rbio *io, int number, rb_long position, const void *data, size_t len)
{
    rbio_file *f;
    int        err = random_file(io, number, &f);
    if(err) return err;
    uint64_t pos;
    err = place(f, position, len, &pos);
    if(err) return err;
    err = put_bytes(io, f, pos, data, len);
    if(!err && f->mode == RBIO_BINARY) f->pos += len;
    return err;
}

int rbio_get_string(rbio *io, int number, rb_long position, rbrt_str *var)
{
    rbio_file *f;
    int        err = random_file(io, number, &f);
    if(err) return err;
    if(f->mode == RBIO_BINARY)
    {
        /* As many characters as the string has: none, and no move, for an empty one. */
        if(var->len == 0) return RB_OK;
        uint64_t pos;
        err = place(f, position, var->len, &pos);
        if(err) return err;
        uint8_t *buf = malloc(var->len);
        if(buf == NULL) return RB_ERR_OUT_OF_MEMORY;
        size_t got;
        err = get_bytes(io, f, pos, buf, var->len, &got);
        f->pos += got;
        if(!err) err = rbrt_str_set(io->heap, var, buf, var->len);
        free(buf);
        return err;
    }
    uint64_t pos;
    err = place(f, position, 2, &pos);
    if(err) return err;
    uint8_t *buf = malloc(f->reclen);
    if(buf == NULL) return RB_ERR_OUT_OF_MEMORY;
    size_t got;
    err = get_bytes(io, f, pos, buf, f->reclen, &got);
    if(!err)
    {
        size_t len = (size_t)buf[0] | (size_t)buf[1] << 8;
        if(len > f->reclen - 2)
            err = RB_ERR_BAD_RECORD_LENGTH;
        else
        {
            f->short_read = got < 2 + len;
            err           = rbrt_str_set(io->heap, var, buf + 2, len);
        }
    }
    free(buf);
    return err;
}

int rbio_put_string(rbio *io, int number, rb_long position, const rbrt_str *s)
{
    rbio_file *f;
    int        err = random_file(io, number, &f);
    if(err) return err;
    if(f->mode == RBIO_BINARY) return rbio_put_data(io, number, position, s->data, s->len);
    uint64_t pos;
    err = place(f, position, 2 + (size_t)s->len, &pos);
    if(err) return err;
    uint8_t *buf = malloc(2 + (size_t)s->len);
    if(buf == NULL) return RB_ERR_OUT_OF_MEMORY;
    buf[0] = (uint8_t)s->len;
    buf[1] = (uint8_t)(s->len >> 8);
    if(s->len) memcpy(buf + 2, s->data, s->len);
    err = put_bytes(io, f, pos, buf, 2 + (size_t)s->len);
    free(buf);
    return err;
}
