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
 * @file text.c
 * @brief PRINT #, WRITE #, INPUT #, LINE INPUT # and INPUT$ on files and devices, as QBasic 1.1 reads and writes text.
 *
 * How INPUT # splits items was measured on QBasic with files holding each case: a number ends at a blank, a comma or
 * a carriage return, and is read as VAL reads it; a string is quoted, or ends at a comma or a carriage return with its
 * blanks around taken off; line feeds and NULs inside items are dropped, ^Z ends the file.
 */

#include "io/internal.h"

#include <stdlib.h>
#include <string.h>

#define ZONE 14  ///< The width of PRINT's zones

/* ---- PRINT # --------------------------------------------------------------------------------------------------- */

static int out_file(rbio *io, int number, rbio_file **f)
{
    int err = rbio_get_file(io, number, f);
    if(err) return err;
    return rbio_check_output(*f);
}

static int newline(rbio *io, rbio_file *f) { return rbio_out(io, f, "\r\n", 2); }

/** Writes a PRINT item, first on a new line when the file's width would cut it. */
static int item(rbio *io, rbio_file *f, const void *data, size_t len)
{
    if(f->width != RBIO_NO_WIDTH && f->column > 0 && f->column + len > f->width)
    {
        int err = newline(io, f);
        if(err) return err;
    }
    return rbio_out(io, f, data, len);
}

static int spaces(rbio *io, rbio_file *f, size_t n)
{
    static const char blanks[] = "                                ";
    while(n > 0)
    {
        size_t k   = n < sizeof(blanks) - 1 ? n : sizeof(blanks) - 1;
        int    err = rbio_out(io, f, blanks, k);
        if(err) return err;
        n -= k;
    }
    return RB_OK;
}

int rbio_print_string(rbio *io, int number, const uint8_t *s, size_t len)
{
    rbio_file *f;
    int        err = out_file(io, number, &f);
    if(err) return err;
    return item(io, f, s, len);
}

int rbio_print_number(rbio *io, int number, rbrt_num n)
{
    rbio_file *f;
    int        err = out_file(io, number, &f);
    if(err) return err;
    char   text[RBRT_NUMBER_TEXT_MAX + 1];
    size_t len;
    err = rbrt_number_text(n, text, &len);
    if(err) return err;
    text[len++] = ' ';
    return item(io, f, text, len);
}

int rbio_print_comma(rbio *io, int number)
{
    rbio_file *f;
    int        err = out_file(io, number, &f);
    if(err) return err;
    size_t zone = ((size_t)f->column / ZONE + 1) * ZONE;
    if(f->width != RBIO_NO_WIDTH && zone >= f->width) return newline(io, f);
    return spaces(io, f, zone - f->column);
}

int rbio_print_tab(rbio *io, int number, int column)
{
    rbio_file *f;
    int        err = out_file(io, number, &f);
    if(err) return err;
    if(column < 1) column = 1;
    column = (column - 1) % f->width + 1;
    if(f->column > column - 1)
    {
        err = newline(io, f);
        if(err) return err;
    }
    return spaces(io, f, (size_t)(column - 1 - f->column));
}

int rbio_print_spc(rbio *io, int number, int count)
{
    rbio_file *f;
    int        err = out_file(io, number, &f);
    if(err) return err;
    if(count < 0) count = 0;
    return spaces(io, f, (size_t)(count % f->width));
}

int rbio_print_newline(rbio *io, int number)
{
    rbio_file *f;
    int        err = out_file(io, number, &f);
    if(err) return err;
    return newline(io, f);
}

static void sink_write(void *context, const uint8_t *data, size_t len)
{
    rbio_file *f = context;
    if(f->pending) return;
    f->pending = rbio_out(f->owner, f, data, len);
}

int rbio_sink_begin(rbio *io, int number, rbrt_sink *sink)
{
    rbio_file *f;
    int        err = out_file(io, number, &f);
    if(err) return err;
    f->pending    = RB_OK;
    f->owner      = io;
    sink->write   = sink_write;
    sink->context = f;
    return RB_OK;
}

int rbio_sink_end(rbio *io, int number)
{
    rbio_file *f;
    int        err = rbio_get_file(io, number, &f);
    if(err) return err;
    err        = f->pending;
    f->pending = RB_OK;
    return err;
}

/* ---- WRITE # --------------------------------------------------------------------------------------------------- */

static int separator(rbio *io, rbio_file *f, bool last) { return last ? newline(io, f) : rbio_out(io, f, ",", 1); }

int rbio_write_number(rbio *io, int number, rbrt_num n, bool last)
{
    rbio_file *f;
    int        err = out_file(io, number, &f);
    if(err) return err;
    char   text[RBRT_NUMBER_TEXT_MAX];
    size_t len;
    err = rbrt_number_text(n, text, &len);
    if(err) return err;
    /* WRITE leaves out the blank STR$ puts before a positive number. */
    size_t skip = text[0] == ' ';
    err         = rbio_out(io, f, text + skip, len - skip);
    if(err) return err;
    return separator(io, f, last);
}

int rbio_write_string(rbio *io, int number, const uint8_t *s, size_t len, bool last)
{
    rbio_file *f;
    int        err = out_file(io, number, &f);
    if(err) return err;
    /* A quote inside the string is written as it is. */
    err = rbio_out(io, f, "\"", 1);
    if(!err) err = rbio_out(io, f, s, len);
    if(!err) err = rbio_out(io, f, "\"", 1);
    if(err) return err;
    return separator(io, f, last);
}

int rbio_write_newline(rbio *io, int number) { return rbio_print_newline(io, number); }

/* ---- Reading ---------------------------------------------------------------------------------------------------- */

/** Bytes an item collects. */
typedef struct
{
    uint8_t *data;
    size_t   len;
    size_t   size;
} bytes;

static int add(bytes *b, uint8_t c)
{
    if(b->len == b->size)
    {
        size_t   size = b->size ? b->size * 2 : 64;
        uint8_t *d    = realloc(b->data, size);
        if(d == NULL) return RB_ERR_OUT_OF_MEMORY;
        b->data = d;
        b->size = size;
    }
    b->data[b->len++] = c;
    return RB_OK;
}

static int in_file(rbio *io, int number, rbio_file **f)
{
    int err = rbio_get_file(io, number, f);
    if(err) return err;
    if((*f)->device == RBIO_DEV_SCRN || (*f)->device == RBIO_DEV_CONS || (*f)->device == RBIO_DEV_LPT)
        return RB_ERR_BAD_FILE_MODE;
    return rbio_check_input(*f);
}

/** Skips the blanks, tabs and line feeds before an item. */
static int skip_leading(rbio *io, rbio_file *f, int *c)
{
    for(;;)
    {
        int err = rbio_peek(io, f, true, c);
        if(err) return err;
        if(*c != ' ' && *c != '\t' && *c != '\n') return RB_OK;
        rbio_take(f);
    }
}

/** Takes a carriage return and the line feed after it. */
static int take_cr(rbio *io, rbio_file *f)
{
    rbio_take(f);
    int c;
    int err = rbio_peek(io, f, true, &c);
    if(err) return err;
    if(c == '\n') rbio_take(f);
    return RB_OK;
}

/** After an item that ended at a blank or a closing quote: the blanks, then a comma or a carriage return. */
static int end_item(rbio *io, rbio_file *f)
{
    int c;
    for(;;)
    {
        int err = rbio_peek(io, f, true, &c);
        if(err) return err;
        if(c != ' ') break;
        rbio_take(f);
    }
    if(c == ',')
        rbio_take(f);
    else if(c == '\r')
        return take_cr(io, f);
    return RB_OK;
}

/** An item or a line the end of the file cuts: done, but past the record buffer's end Field overflow. */
static int item_end(const rbio_file *f) { return rbio_buffered(f) ? RB_ERR_FIELD_OVERFLOW : RB_OK; }

static int number_item(rbio *io, rbio_file *f, bytes *b)
{
    int c;
    int err = skip_leading(io, f, &c);
    if(err) return err;
    if(c < 0) return rbio_past_end(f);
    for(;;)
    {
        err = rbio_peek(io, f, true, &c);
        if(err) return err;
        if(c < 0) return item_end(f);
        if(c == ',')
        {
            rbio_take(f);
            return RB_OK;
        }
        if(c == '\r') return take_cr(io, f);
        if(c == ' ') return end_item(io, f);
        rbio_take(f);
        if(c != '\n' && c != 0)
        {
            err = add(b, (uint8_t)c);
            if(err) return err;
        }
    }
}

static int string_item(rbio *io, rbio_file *f, bytes *b)
{
    int c;
    int err = skip_leading(io, f, &c);
    if(err) return err;
    if(c < 0) return rbio_past_end(f);
    if(c == '"')
    {
        rbio_take(f);
        for(;;)
        {
            err = rbio_peek(io, f, true, &c);
            if(err) return err;
            if(c < 0) return item_end(f);
            rbio_take(f);
            if(c == '"') return end_item(io, f);
            if(c != 0)
            {
                err = add(b, (uint8_t)c);
                if(err) return err;
            }
        }
    }
    bool after_lf = false;
    for(;;)
    {
        err = rbio_peek(io, f, true, &c);
        if(err) return err;
        if(c < 0)
        {
            err = item_end(f);
            if(err) return err;
            break;
        }
        if(c == ',')
        {
            rbio_take(f);
            break;
        }
        if(c == '\r' && !after_lf)
        {
            err = take_cr(io, f);
            if(err) return err;
            break;
        }
        rbio_take(f);
        /* A line feed, a carriage return after one and a NUL are dropped. */
        bool dropped = c == '\n' || c == 0 || (c == '\r' && after_lf);
        after_lf     = c == '\n';
        if(!dropped)
        {
            err = add(b, (uint8_t)c);
            if(err) return err;
        }
    }
    while(b->len > 0 && b->data[b->len - 1] == ' ') b->len--;
    return RB_OK;
}

static int set_string(rbio *io, rbrt_str *out, const bytes *b)
{
    if(b->len > RB_STRING_MAX) return RB_ERR_OUT_OF_STRING_SPACE;
    return rbrt_str_set(io->heap, out, b->data, b->len);
}

int rbio_input_string(rbio *io, int number, rbrt_str *out)
{
    rbio_file *f;
    int        err = in_file(io, number, &f);
    if(err) return err;
    bytes b = {0};
    err     = string_item(io, f, &b);
    if(!err) err = set_string(io, out, &b);
    free(b.data);
    return err;
}

int rbio_input_number(rbio *io, int number, rb_type type, rbrt_num *out)
{
    rbio_file *f;
    int        err = in_file(io, number, &f);
    if(err) return err;
    bytes b = {0};
    err     = number_item(io, f, &b);
    if(!err)
    {
        rb_double v = 0;
        err         = rbrt_val(b.data, b.len, &v);
        if(err == RB_ERR_TYPE_MISMATCH) v = 0, err = RB_OK;
        if(!err) err = rbrt_convert(rbrt_double(v), type, out);
    }
    free(b.data);
    return err;
}

int rbio_line_input(rbio *io, int number, rbrt_str *out)
{
    rbio_file *f;
    int        err = in_file(io, number, &f);
    if(err) return err;
    int c;
    err = rbio_peek(io, f, true, &c);
    if(err) return err;
    if(c < 0) return rbio_past_end(f);
    bytes b        = {0};
    bool  after_lf = false;
    for(;;)
    {
        err = rbio_peek(io, f, true, &c);
        if(!err && c < 0) err = item_end(f);
        if(err || c < 0) break;
        if(c == '\r' && !after_lf)
        {
            err = take_cr(io, f);
            break;
        }
        rbio_take(f);
        after_lf = c == '\n';
        if(c != 0 && (err = add(&b, (uint8_t)c)) != RB_OK) break;
    }
    if(!err) err = set_string(io, out, &b);
    free(b.data);
    return err;
}

int rbio_input_chars(rbio *io, int number, int count, rbrt_str *out)
{
    rbio_file *f;
    int        err = rbio_get_file(io, number, &f);
    if(err) return err;
    if(count < 1 || count > RB_STRING_MAX) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(f->device == RBIO_DEV_SCRN || f->device == RBIO_DEV_CONS || f->device == RBIO_DEV_LPT)
        return RB_ERR_BAD_FILE_MODE;
    uint8_t *buf = malloc((size_t)count);
    if(buf == NULL) return RB_ERR_OUT_OF_MEMORY;
    size_t got = 0;
    if(f->mode == RBIO_BINARY)
    {
        /* A BINARY file gives what it has. */
        if(!(f->access & RBIO_ACCESS_READ))
            err = RB_ERR_PATH_FILE_ACCESS;
        else
            err = rbio_read_at(io, f, f->pos, buf, (size_t)count, &got);
        if(!err) f->pos += got;
    }
    else if(f->mode == RBIO_OUTPUT || f->mode == RBIO_APPEND)
        err = RB_ERR_INPUT_PAST_END;
    else
    {
        while(got < (size_t)count)
        {
            int c;
            err = rbio_peek(io, f, false, &c);
            if(err) break;
            if(c < 0)
            {
                err = rbio_past_end(f);
                break;
            }
            rbio_take(f);
            buf[got++] = (uint8_t)c;
        }
    }
    if(!err) err = rbrt_str_set(io->heap, out, buf, got);
    free(buf);
    return err;
}
