// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file open.c
 * @brief OPEN, CLOSE and the functions of an open file (EOF, LOF, LOC, SEEK), with each file's cache of bytes.
 *
 * What QBasic 1.1 does was measured on it: which modes each device takes, which errors OPEN gives, when a file may be
 * opened twice, and how LOC counts (128-byte blocks in sequential files, records in RANDOM ones, bytes in BINARY ones).
 */

#include "io/internal.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#define PATH_MAX_LEN 1024

void rbio_init(rbio *io, const rbio_host *host, void *ctx, rbrt_heap *heap)
{
    memset(io, 0, sizeof(*io));
    io->host = host;
    io->ctx  = ctx;
    io->heap = heap;
}

void rbio_free(rbio *io)
{
    rbio_close_all(io);
    for(size_t i = 0; i < io->nenv; i++) free(io->env[i].text);
    free(io->env);
    free(io->command);
    io->env     = NULL;
    io->nenv    = 0;
    io->command = NULL;
}

int rbio_get_file(rbio *io, int number, rbio_file **f)
{
    if(number < 1 || number > RBIO_FILES_MAX || io->files[number] == NULL) return RB_ERR_BAD_FILE_NAME_OR_NUMBER;
    *f = io->files[number];
    return RB_OK;
}

int rbio_cstr(const rbrt_str *s, char *buf, size_t size)
{
    if(s->len >= size || (s->len && memchr(s->data, 0, s->len) != NULL)) return RB_ERR_BAD_FILE_NAME;
    if(s->len) memcpy(buf, s->data, s->len);
    buf[s->len] = 0;
    return RB_OK;
}

bool rbio_wild(const char *name) { return strpbrk(name, "*?") != NULL; }

/* ---- The cache ----------------------------------------------------------------------------------------------- */

int rbio_flush(rbio *io, rbio_file *f)
{
    if(!f->dirty) return RB_OK;
    f->dirty = false;
    int err  = io->host->write(io->ctx, f->handle, f->cache_pos, f->cache, f->cache_len);
    if(err) f->cache_len = 0;
    return err;
}

int rbio_size(rbio *io, rbio_file *f, uint64_t *size)
{
    int err = io->host->size(io->ctx, f->handle, size);
    if(err) return err;
    if(f->dirty && f->cache_pos + f->cache_len > *size) *size = f->cache_pos + f->cache_len;
    return RB_OK;
}

int rbio_read_at(rbio *io, rbio_file *f, uint64_t pos, void *buf, size_t len, size_t *got)
{
    int err = rbio_flush(io, f);
    if(err) return err;
    f->cache_len = 0;
    *got         = 0;
    if(len == 0) return RB_OK;
    return io->host->read(io->ctx, f->handle, pos, buf, len, got);
}

int rbio_write_at(rbio *io, rbio_file *f, uint64_t pos, const void *buf, size_t len)
{
    int err = rbio_flush(io, f);
    if(err) return err;
    f->cache_len = 0;
    if(len == 0) return RB_OK;
    return io->host->write(io->ctx, f->handle, pos, buf, len);
}

/** Writes text at the file's position through the cache. */
static int cache_write(rbio *io, rbio_file *f, const uint8_t *data, size_t len)
{
    if(!f->dirty || f->pos != f->cache_pos + f->cache_len || f->cache_len + len > RBIO_CACHE)
    {
        int err = rbio_flush(io, f);
        if(err) return err;
        f->cache_pos = f->pos;
        f->cache_len = 0;
    }
    if(len > RBIO_CACHE)
    {
        int err = io->host->write(io->ctx, f->handle, f->pos, data, len);
        if(err) return err;
    }
    else
    {
        memcpy(f->cache + f->cache_len, data, len);
        f->cache_len += len;
        f->dirty = true;
    }
    f->pos += len;
    return RB_OK;
}

/* ---- Reading text --------------------------------------------------------------------------------------------- */

bool rbio_buffered(const rbio_file *f) { return f->mode == RBIO_RANDOM && f->device == RBIO_DEV_FILE; }

int rbio_past_end(const rbio_file *f) { return rbio_buffered(f) ? RB_ERR_FIELD_OVERFLOW : RB_ERR_INPUT_PAST_END; }

int rbio_peek(rbio *io, rbio_file *f, bool text, int *c)
{
    if(rbio_buffered(f))
    {
        *c = f->buffer_pos < f->reclen ? f->buffer[f->buffer_pos] : -1;
        return RB_OK;
    }
    switch(f->device)
    {
        case RBIO_DEV_KYBD:
            if(f->peeked < 0)
            {
                uint8_t b;
                if(io->host->keyboard_read == NULL) return RB_ERR_ADVANCED_FEATURE;
                int err = io->host->keyboard_read(io->ctx, &b);
                if(err) return err;
                f->peeked = b;
            }
            *c = f->peeked;
            return RB_OK;
        case RBIO_DEV_COM:
            if(f->peeked < 0)
            {
                uint8_t b;
                size_t  got = 0;
                int     err = io->host->com_read(io->ctx, f->handle, &b, 1, &got);
                if(err) return err;
                if(got) f->peeked = b;
            }
            *c = f->peeked;
            if(*c == RBIO_EOF && text && f->com.asc) *c = -1;
            return RB_OK;
        case RBIO_DEV_FILE:
            break;
        default:
            *c = -1;
            return RB_OK;
    }
    if(f->pos < f->cache_pos || f->pos >= f->cache_pos + f->cache_len)
    {
        int err = rbio_flush(io, f);
        if(err) return err;
        f->cache_pos = f->pos;
        f->cache_len = 0;
        err          = io->host->read(io->ctx, f->handle, f->pos, f->cache, RBIO_CACHE, &f->cache_len);
        if(err) return err;
    }
    if(f->pos >= f->cache_pos + f->cache_len)
        *c = -1;
    else
    {
        *c = f->cache[f->pos - f->cache_pos];
        if(*c == RBIO_EOF && text) *c = -1;
    }
    return RB_OK;
}

void rbio_take(rbio_file *f)
{
    if(rbio_buffered(f))
        f->buffer_pos++;
    else if(f->device == RBIO_DEV_FILE)
        f->pos++;
    else
        f->peeked = -1;
}

/* ---- Writing text -------------------------------------------------------------------------------------------- */

int rbio_out(rbio *io, rbio_file *f, const void *data, size_t len)
{
    const uint8_t *d   = data;
    int            err = RB_OK;
    size_t         n   = len;
    if(rbio_buffered(f))
    {
        size_t room = f->reclen - f->buffer_pos;
        if(n > room) n = room;
        memcpy(f->buffer + f->buffer_pos, d, n);
        f->buffer_pos += (uint32_t)n;
        if(n < len) err = RB_ERR_FIELD_OVERFLOW;
    }
    else
    {
        switch(f->device)
        {
            case RBIO_DEV_FILE:
                err = cache_write(io, f, d, len);
                break;
            case RBIO_DEV_SCRN:
            {
                /* The screen device takes a carriage return and the line feed after it as one new line, as QBasic's
                   did; either alone starts a line too. */
                size_t start = 0;
                for(size_t i = 0; i < len && !err; i++)
                {
                    bool lf_after_cr = d[i] == '\n' && (i > 0 ? d[i - 1] == '\r' : f->after_cr);
                    if(!lf_after_cr) continue;
                    if(i > start) err = io->host->screen_write(io->ctx, d + start, i - start);
                    start = i + 1;
                }
                if(!err && start < len) err = io->host->screen_write(io->ctx, d + start, len - start);
                if(len) f->after_cr = d[len - 1] == '\r';
                break;
            }
            case RBIO_DEV_CONS:
                err = io->host->console_write ? io->host->console_write(io->ctx, d, len) : RB_ERR_ADVANCED_FEATURE;
                break;
            case RBIO_DEV_LPT:
                err = io->host->printer_write(io->ctx, f->handle, d, len);
                break;
            case RBIO_DEV_COM:
                if(f->com.lf)
                {
                    /* LF: each carriage return is followed by a line feed. */
                    size_t start = 0;
                    for(size_t i = 0; i < len && !err; i++)
                        if(d[i] == '\r')
                        {
                            err   = io->host->com_write(io->ctx, f->handle, d + start, i + 1 - start);
                            start = i + 1;
                            if(!err) err = io->host->com_write(io->ctx, f->handle, (const uint8_t *)"\n", 1);
                        }
                    if(!err && start < len) err = io->host->com_write(io->ctx, f->handle, d + start, len - start);
                }
                else
                    err = io->host->com_write(io->ctx, f->handle, d, len);
                break;
            default:
                err = RB_ERR_BAD_FILE_MODE;
                break;
        }
    }
    for(size_t i = 0; i < n; i++)
        if(d[i] == '\r' || d[i] == '\n')
            f->column = 0;
        else if(f->column < UINT16_MAX)
            f->column++;
    return err;
}

int rbio_check_output(const rbio_file *f)
{
    if(f->mode == RBIO_INPUT || f->mode == RBIO_BINARY || f->device == RBIO_DEV_KYBD) return RB_ERR_BAD_FILE_MODE;
    return RB_OK;
}

int rbio_check_input(const rbio_file *f)
{
    if(f->mode == RBIO_BINARY) return RB_ERR_BAD_FILE_MODE;
    /* QBasic reads a file open for OUTPUT or APPEND as one at its end. */
    if(f->mode == RBIO_OUTPUT || f->mode == RBIO_APPEND) return RB_ERR_INPUT_PAST_END;
    return RB_OK;
}

/* ---- OPEN ------------------------------------------------------------------------------------------------------ */

/** A device's name at the start of a file name: its kind and port, or RBIO_DEV_FILE. */
static int device_of(const char *name, rbio_device *dev, int *port, const char **rest)
{
    const char *colon = strchr(name, ':');
    *dev              = RBIO_DEV_FILE;
    *port             = 0;
    if(colon == NULL || colon - name < 2) return RB_OK;
    for(const char *p = name; p < colon; p++)
        if(*p == '\\' || *p == '/' || *p == '.' || *p == ' ') return RB_OK;
    char   word[8];
    size_t len = (size_t)(colon - name);
    if(len > 5) return RB_ERR_BAD_FILE_NAME;
    for(size_t i = 0; i < len; i++) word[i] = (char)toupper((unsigned char)name[i]);
    word[len] = 0;
    *rest     = colon + 1;
    if(strcmp(word, "SCRN") == 0)
        *dev = RBIO_DEV_SCRN;
    else if(strcmp(word, "CONS") == 0)
        *dev = RBIO_DEV_CONS;
    else if(strcmp(word, "KYBD") == 0)
        *dev = RBIO_DEV_KYBD;
    else if(len == 4 && memcmp(word, "LPT", 3) == 0 && word[3] >= '1' && word[3] <= '3')
        *dev = RBIO_DEV_LPT, *port = word[3] - '0';
    else if(len == 4 && memcmp(word, "COM", 3) == 0 && word[3] >= '1' && word[3] <= '2')
        *dev = RBIO_DEV_COM, *port = word[3] - '0';
    else
        return RB_ERR_BAD_FILE_NAME;
    return RB_OK;
}

/** Whether a device takes a mode, as QBasic's devices do. */
static bool device_mode(rbio_device dev, rbio_mode mode)
{
    switch(dev)
    {
        case RBIO_DEV_SCRN:
        case RBIO_DEV_LPT:
            return mode == RBIO_OUTPUT || mode == RBIO_RANDOM;
        case RBIO_DEV_CONS:
            return mode == RBIO_OUTPUT;
        case RBIO_DEV_KYBD:
            return mode == RBIO_INPUT;
        case RBIO_DEV_COM:
            return mode != RBIO_BINARY;
        default:
            return true;
    }
}

static bool writes(rbio_mode m) { return m == RBIO_OUTPUT || m == RBIO_APPEND; }

static void free_file(rbio_file *f)
{
    free(f->buffer);
    free(f->fields);
    free(f->path);
    free(f);
}

/** Opens a file of the file system for a mode, as QBasic does. */
static int open_file(rbio *io, rbio_file *f, const char *name, unsigned access, rbio_share share)
{
    const rbio_host *h = io->host;
    if(name[0] == 0) return RB_ERR_BAD_FILE_NAME_OR_NUMBER;
    if(rbio_wild(name)) return RB_ERR_BAD_FILE_NAME;
    char full[PATH_MAX_LEN];
    int  err = h->full_path(io->ctx, name, full, sizeof(full));
    if(err) return err;
    for(int i = 1; i <= RBIO_FILES_MAX; i++)
    {
        rbio_file *o = io->files[i];
        if(o != NULL && o->path != NULL && strcmp(o->path, full) == 0 && writes(f->mode))
            return RB_ERR_FILE_ALREADY_OPEN;
    }
    switch(f->mode)
    {
        case RBIO_INPUT:
            err = h->open(io->ctx, name, RBIO_ACCESS_READ, RBIO_OPEN_EXISTING, share, &f->handle);
            break;
        case RBIO_OUTPUT:
            err = h->open(io->ctx, name, RBIO_ACCESS_WRITE, RBIO_CREATE, share, &f->handle);
            break;
        case RBIO_APPEND:
            err = h->open(io->ctx, name, RBIO_ACCESS_WRITE, RBIO_OPEN_ALWAYS, share, &f->handle);
            break;
        default:
            if(access != RBIO_ACCESS_DEFAULT)
            {
                rbio_create create = access == RBIO_ACCESS_READ ? RBIO_OPEN_EXISTING : RBIO_OPEN_ALWAYS;
                err                = h->open(io->ctx, name, access, create, share, &f->handle);
            }
            else
            {
                /* Without ACCESS, a file that cannot be written is opened to be read, and one that cannot be read to be
                 * written. */
                access = RBIO_ACCESS_READ | RBIO_ACCESS_WRITE;
                err    = h->open(io->ctx, name, access, RBIO_OPEN_ALWAYS, share, &f->handle);
                if(err == RB_ERR_PATH_FILE_ACCESS)
                {
                    access = RBIO_ACCESS_READ;
                    err    = h->open(io->ctx, name, access, RBIO_OPEN_EXISTING, share, &f->handle);
                }
                if(err == RB_ERR_PATH_FILE_ACCESS)
                {
                    access = RBIO_ACCESS_WRITE;
                    err    = h->open(io->ctx, name, access, RBIO_OPEN_ALWAYS, share, &f->handle);
                }
            }
            break;
    }
    if(err) return err;
    f->access = f->mode == RBIO_INPUT ? RBIO_ACCESS_READ : writes(f->mode) ? RBIO_ACCESS_WRITE : access;
    f->path   = malloc(strlen(full) + 1);
    if(f->path == NULL)
    {
        h->close(io->ctx, f->handle);
        return RB_ERR_OUT_OF_MEMORY;
    }
    strcpy(f->path, full);
    if(f->mode == RBIO_APPEND)
    {
        uint64_t size;
        err = h->size(io->ctx, f->handle, &size);
        if(err)
        {
            h->close(io->ctx, f->handle);
            return err;
        }
        f->pos = size;
    }
    return RB_OK;
}

static int open_device(rbio *io, rbio_file *f, const char *rest)
{
    const rbio_host *h = io->host;
    if(!device_mode(f->device, f->mode)) return RB_ERR_BAD_FILE_MODE;
    f->access = RBIO_ACCESS_READ | RBIO_ACCESS_WRITE;
    switch(f->device)
    {
        case RBIO_DEV_SCRN:
            if(h->screen_write == NULL) return RB_ERR_ADVANCED_FEATURE;
            f->width = (uint16_t)(h->screen_width ? h->screen_width(io->ctx) : 80);
            return RB_OK;
        case RBIO_DEV_LPT:
        {
            if(h->printer_open == NULL) return RB_ERR_ADVANCED_FEATURE;
            f->width = 80;
            int err  = h->printer_open(io->ctx, f->port, &f->handle);
            if(err == RB_ERR_DEVICE_UNAVAILABLE)
            {
                // QBasic notes a printer port that is not there for ERDEV and ERDEV$ (D339)
                char name[] = "LPT1";
                name[3]     = (char)('0' + f->port);
                rbio_device_error(io, 1, name);
            }
            return err;
        }
        case RBIO_DEV_COM:
        {
            int err = rbio_com_parse((const uint8_t *)rest, strlen(rest), &f->com);
            if(err) return err;
            for(int i = 1; i <= RBIO_FILES_MAX; i++)
            {
                rbio_file *o = io->files[i];
                if(o != NULL && o->device == RBIO_DEV_COM && o->port == f->port) return RB_ERR_FILE_ALREADY_OPEN;
            }
            if(h->com_open == NULL) return RB_ERR_DEVICE_UNAVAILABLE;
            return h->com_open(io->ctx, f->port, &f->com, &f->handle);
        }
        default:
            return RB_OK;
    }
}

int rbio_open(rbio *io, const rbrt_str *name, rbio_mode mode, unsigned access, rbio_share share, int number, int reclen)
{
    if(number < 1 || number > RBIO_FILES_MAX) return RB_ERR_BAD_FILE_NAME_OR_NUMBER;
    if(io->files[number] != NULL) return RB_ERR_FILE_ALREADY_OPEN;
    if(reclen != RBIO_NONE && (reclen < 1 || reclen > RB_STRING_MAX)) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    char path[PATH_MAX_LEN];
    int  err = rbio_cstr(name, path, sizeof(path));
    if(err) return err;
    rbio_file *f = calloc(1, sizeof(*f));
    if(f == NULL) return RB_ERR_OUT_OF_MEMORY;
    f->mode   = mode;
    f->width  = RBIO_NO_WIDTH;
    f->next   = 1;
    f->peeked = -1;
    f->reclen = reclen == RBIO_NONE ? 128 : (uint32_t)reclen;
    if(mode == RBIO_RANDOM)
    {
        f->buffer = calloc(1, f->reclen);
        if(f->buffer == NULL)
        {
            free_file(f);
            return RB_ERR_OUT_OF_MEMORY;
        }
    }
    const char *rest = "";
    err              = device_of(path, &f->device, &f->port, &rest);
    if(!err) err = f->device == RBIO_DEV_FILE ? open_file(io, f, path, access, share) : open_device(io, f, rest);
    if(err)
    {
        free_file(f);
        return err;
    }
    rbio_assign_handle(io, f);
    io->files[number] = f;
    return RB_OK;
}

int rbio_open_old(rbio *io, const rbrt_str *mode, int number, const rbrt_str *name, int reclen)
{
    rbio_mode m;
    switch(mode->len ? toupper(mode->data[0]) : 0)
    {
        case 'O':
            m = RBIO_OUTPUT;
            break;
        case 'I':
            m = RBIO_INPUT;
            break;
        case 'A':
            m = RBIO_APPEND;
            break;
        case 'R':
            m = RBIO_RANDOM;
            break;
        case 'B':
            m = RBIO_BINARY;
            break;
        default:
            return RB_ERR_BAD_FILE_MODE;
    }
    return rbio_open(io, name, m, RBIO_ACCESS_DEFAULT, RBIO_SHARE_COMPAT, number, reclen);
}

/* ---- CLOSE ---------------------------------------------------------------------------------------------------- */

int rbio_close(rbio *io, int number)
{
    if(number < 1 || number > RBIO_FILES_MAX || io->files[number] == NULL) return RB_OK;
    rbio_file       *f   = io->files[number];
    const rbio_host *h   = io->host;
    int              err = RB_OK;
    io->files[number]    = NULL;
    /* FIELD's variables that still name the buffer become empty strings. */
    for(size_t i = 0; i < f->nfields; i++)
    {
        rbrt_str *v = f->fields[i];
        if(v->data != NULL && v->data >= f->buffer && v->data < f->buffer + f->reclen)
        {
            v->data = NULL;
            v->len  = 0;
        }
    }
    switch(f->device)
    {
        case RBIO_DEV_FILE:
            err = rbio_flush(io, f);
            {
                int e = h->close(io->ctx, f->handle);
                if(!err) err = e;
            }
            break;
        case RBIO_DEV_LPT:
            err = h->printer_close(io->ctx, f->handle);
            break;
        case RBIO_DEV_COM:
            err = h->com_close(io->ctx, f->handle);
            break;
        default:
            break;
    }
    free_file(f);
    return err;
}

int rbio_close_all(rbio *io)
{
    int err = RB_OK;
    for(int i = 1; i <= RBIO_FILES_MAX; i++)
    {
        int e = rbio_close(io, i);
        if(!err) err = e;
    }
    return err;
}

int rbio_freefile(rbio *io, rb_integer *out)
{
    for(int i = 1; i <= RBIO_FILES_MAX; i++)
        if(io->files[i] == NULL)
        {
            *out = (rb_integer)i;
            return RB_OK;
        }
    return RB_ERR_TOO_MANY_FILES;
}

/* ---- EOF, LOF, LOC, SEEK -------------------------------------------------------------------------------------- */

int rbio_eof(rbio *io, int number, rb_integer *out)
{
    rbio_file *f;
    int        err = rbio_get_file(io, number, &f);
    if(err) return err;
    switch(f->device)
    {
        case RBIO_DEV_SCRN:
        case RBIO_DEV_LPT:
            return RB_ERR_ILLEGAL_FUNCTION_CALL;
        case RBIO_DEV_CONS:
            return RB_ERR_BAD_FILE_MODE;
        case RBIO_DEV_KYBD:
            *out = 0;
            return RB_OK;
        case RBIO_DEV_COM:
        {
            size_t waiting, room;
            err = io->host->com_status(io->ctx, f->handle, &waiting, &room);
            if(err) return err;
            *out = waiting || f->peeked >= 0 ? 0 : -1;
            return RB_OK;
        }
        default:
            break;
    }
    if(f->mode == RBIO_OUTPUT || f->mode == RBIO_APPEND) return RB_ERR_BAD_FILE_MODE;
    if(f->mode == RBIO_RANDOM || f->mode == RBIO_BINARY)
    {
        *out = f->short_read ? -1 : 0;
        return RB_OK;
    }
    int c;
    err = rbio_peek(io, f, true, &c);
    if(err) return err;
    *out = c < 0 ? -1 : 0;
    return RB_OK;
}

int rbio_lof(rbio *io, int number, rb_long *out)
{
    rbio_file *f;
    int        err = rbio_get_file(io, number, &f);
    if(err) return err;
    switch(f->device)
    {
        case RBIO_DEV_FILE:
        {
            uint64_t size;
            err = rbio_size(io, f, &size);
            if(err) return err;
            *out = size > INT32_MAX ? INT32_MAX : (rb_long)size;
            return RB_OK;
        }
        case RBIO_DEV_COM:
        {
            size_t waiting, room;
            err = io->host->com_status(io->ctx, f->handle, &waiting, &room);
            if(err) return err;
            *out = (rb_long)room;
            return RB_OK;
        }
        case RBIO_DEV_CONS:
            return RB_ERR_BAD_FILE_MODE;
        default:
            return RB_ERR_ILLEGAL_FUNCTION_CALL;
    }
}

int rbio_loc(rbio *io, int number, rb_long *out)
{
    rbio_file *f;
    int        err = rbio_get_file(io, number, &f);
    if(err) return err;
    switch(f->device)
    {
        case RBIO_DEV_FILE:
            break;
        case RBIO_DEV_COM:
        {
            size_t waiting, room;
            err = io->host->com_status(io->ctx, f->handle, &waiting, &room);
            if(err) return err;
            *out = (rb_long)waiting + (f->peeked >= 0);
            return RB_OK;
        }
        case RBIO_DEV_CONS:
            return RB_ERR_BAD_FILE_MODE;
        default:
            return RB_ERR_ILLEGAL_FUNCTION_CALL;
    }
    uint64_t v;
    switch(f->mode)
    {
        case RBIO_RANDOM:
            v = f->next - 1;
            break;
        case RBIO_BINARY:
            v = f->pos;
            break;
        /* Sequential files count 128-byte blocks: those written, or those read, the first counting from the start. */
        case RBIO_INPUT:
            v = f->pos == 0 ? 1 : (f->pos + 127) / 128;
            break;
        default:
            v = f->pos / 128;
            break;
    }
    *out = v > INT32_MAX ? INT32_MAX : (rb_long)v;
    return RB_OK;
}

int rbio_seek_pos(rbio *io, int number, rb_long *out)
{
    rbio_file *f;
    int        err = rbio_get_file(io, number, &f);
    if(err) return err;
    uint64_t v = f->device != RBIO_DEV_FILE ? 0 : f->mode == RBIO_RANDOM ? f->next : f->pos + 1;
    *out       = v > INT32_MAX ? INT32_MAX : (rb_long)v;
    return RB_OK;
}

int rbio_seek(rbio *io, int number, rb_long position)
{
    rbio_file *f;
    int        err = rbio_get_file(io, number, &f);
    if(err) return err;
    if(position < 1) return RB_ERR_BAD_RECORD_NUMBER;
    if(f->device != RBIO_DEV_FILE) return RB_OK;
    f->short_read = false;
    if(f->mode == RBIO_RANDOM)
    {
        f->next = (uint32_t)position;
        return RB_OK;
    }
    if(f->mode != RBIO_INPUT)
    {
        err = rbio_flush(io, f);
        if(err) return err;
    }
    f->pos = (uint64_t)position - 1;
    return RB_OK;
}

int rbio_lock(rbio *io, int number, rb_long first, rb_long last, bool lock)
{
    rbio_file *f;
    int        err = rbio_get_file(io, number, &f);
    if(err) return err;
    if(f->device != RBIO_DEV_FILE) return RB_OK;
    if((first != RBIO_NONE && first < 1) || (last != RBIO_NONE && last < 1)) return RB_ERR_BAD_RECORD_NUMBER;
    uint64_t pos = 0, len = UINT64_MAX >> 1;
    if(f->mode == RBIO_RANDOM || f->mode == RBIO_BINARY)
    {
        uint64_t unit = f->mode == RBIO_RANDOM ? f->reclen : 1;
        if(first == RBIO_NONE && last != RBIO_NONE) first = 1;
        if(first != RBIO_NONE)
        {
            if(last == RBIO_NONE) last = first;
            /* DOS refuses a range that ends before it starts, and QBasic gives what DOS says. */
            if(last < first) return RB_ERR_PERMISSION_DENIED;
            pos = (uint64_t)(first - 1) * unit;
            len = (uint64_t)(last - first + 1) * unit;
        }
    }
    if(io->host->lock == NULL) return RB_ERR_ADVANCED_FEATURE;
    return io->host->lock(io->ctx, f->handle, pos, len, lock);
}

int rbio_width(rbio *io, int number, int width)
{
    rbio_file *f;
    int        err = rbio_get_file(io, number, &f);
    if(err) return err;
    if(width < 1 || width > 255) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    f->width = (uint16_t)width;
    return RB_OK;
}