// SPDX-License-Identifier: MIT
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the MIT license, as libuv is; see third_party/cmake/Utilities/cmlibuv/LICENSE.
 */
/**
 * @file stream.c
 * @brief libuv's pipes, TTYs and streams on DOS64.
 *
 * DOS64 has no pipes (D120): a pipe is a temporary file with two handles, duplicates of one open file, so that both see
 * what is written. They share its position: the pipe keeps how far it was read, and puts the position there before a
 * read, and at the end before a write. A program writes all it writes before uv_spawn() returns, so a read gives what
 * is there and then the end of the file. The file is removed when its last end is closed. Writes are done when
 * uv_write() returns; to the console, a line's end becomes CR LF.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "internal.h"

/** The pipes that are open: their files and the ends not closed yet. */
typedef struct
{
    int     fds[2];
    int64_t read_offset;  ///< How far the pipe was read.
    char    path[260];
} pipe_file;

static pipe_file pipes[32];
static unsigned  pipe_counter;

static pipe_file *find_pipe(int fd, int *end)
{
    for(size_t i = 0; i < sizeof(pipes) / sizeof(pipes[0]); i++)
        for(int e = 0; e < 2; e++)
            if(pipes[i].path[0] && pipes[i].fds[e] == fd)
            {
                if(end) *end = e;
                return &pipes[i];
            }

    return NULL;
}

int uv__dos64_pipe_end(int fd)
{
    int end;

    return find_pipe(fd, &end) ? (end == 0) : -1;
}

int uv__dos64_make_pipe(int fds[2])
{
    pipe_file  *pipe      = NULL;
    const char *directory = getenv("TMP");

    for(size_t i = 0; i < sizeof(pipes) / sizeof(pipes[0]) && !pipe; i++)
        if(!pipes[i].path[0]) pipe = &pipes[i];

    if(pipe == NULL) return UV_EMFILE;

    if(directory == NULL || !*directory) directory = getenv("TEMP");

    if(directory == NULL || !*directory) directory = ".";

    for(int attempt = 0; attempt < 100; attempt++)
    {
        size_t  length = strlen(directory);
        int64_t writer;

        snprintf(pipe->path, sizeof(pipe->path), "%s%sUV%06X.TMP", directory,
                 length && directory[length - 1] != '\\' && directory[length - 1] != '/' ? "\\" : "",
                 (unsigned)((dos64_get_pib()->id * 4099u + pipe_counter++) & 0xFFFFFF));

        writer = dos64_open(pipe->path, DOS64_OPEN_READ_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_EXCLUSIVE, 0);

        if(writer < 0) continue;

        int64_t reader = dos64_duplicate(writer);

        if(reader < 0)
        {
            dos64_close(writer);
            dos64_delete(pipe->path);
            pipe->path[0] = '\0';
            return uv__dos64_error(reader);
        }

        pipe->fds[0] = fds[0] = (int)reader;
        pipe->fds[1] = fds[1] = (int)writer;
        pipe->read_offset     = 0;

        return 0;
    }

    pipe->path[0] = '\0';

    return UV_EEXIST;
}

void uv__dos64_pipe_prepare(int fd)
{
    int        end;
    pipe_file *pipe = find_pipe(fd, &end);

    if(pipe == NULL) return;

    if(end == 0)
        dos64_seek(fd, pipe->read_offset, DOS64_SEEK_SET);
    else
        dos64_seek(fd, 0, DOS64_SEEK_END);
}

void uv__dos64_pipe_read(int fd)
{
    int        end;
    pipe_file *pipe = find_pipe(fd, &end);

    if(pipe == NULL || end != 0) return;

    int64_t position = dos64_seek(fd, 0, DOS64_SEEK_CURRENT);

    if(position >= 0) pipe->read_offset = position;
}

void uv__dos64_close(int fd)
{
    int        end;
    pipe_file *pipe = find_pipe(fd, &end);

    dos64_close(fd);

    if(pipe == NULL) return;

    pipe->fds[end] = -1;

    if(pipe->fds[0] < 0 && pipe->fds[1] < 0)
    {
        dos64_delete(pipe->path);
        pipe->path[0] = '\0';
    }
}

int uv_pipe(uv_file fds[2], int read_flags, int write_flags)
{
    (void)read_flags;
    (void)write_flags;

    return uv__dos64_make_pipe(fds);
}

// ----- Streams

void uv__stream_init(uv_loop_t *loop, uv_stream_t *stream, uv_handle_type type)
{
    uv__handle_init(loop, (uv_handle_t *)stream, type);
    stream->read_cb          = NULL;
    stream->alloc_cb         = NULL;
    stream->write_queue_size = 0;
    stream->fd               = -1;
    uv__queue_init(&stream->reading_queue);
}

void uv__stream_close(uv_stream_t *stream)
{
    uv_read_stop(stream);

    // The standard handles stay the program's.
    if(stream->fd > 2) uv__dos64_close(stream->fd);

    stream->fd = -1;
    uv__handle_stop(stream);
}

int uv_pipe_init(uv_loop_t *loop, uv_pipe_t *handle, int ipc)
{
    if(ipc) return UV_ENOTSUP;

    uv__stream_init(loop, (uv_stream_t *)handle, UV_NAMED_PIPE);
    handle->ipc = 0;

    return 0;
}

int uv_pipe_open(uv_pipe_t *handle, uv_file fd)
{
    int end = uv__dos64_pipe_end(fd);

    handle->fd = fd;

    if(end == 1)
        handle->flags |= UV_HANDLE_READABLE;
    else if(end == 0)
        handle->flags |= UV_HANDLE_WRITABLE;
    else
        handle->flags |= UV_HANDLE_READABLE | UV_HANDLE_WRITABLE;

    return 0;
}

int uv_tty_init(uv_loop_t *loop, uv_tty_t *tty, uv_file fd, int unused)
{
    (void)unused;

    uv__stream_init(loop, (uv_stream_t *)tty, UV_TTY);
    tty->fd   = fd;
    tty->mode = UV_TTY_MODE_NORMAL;
    tty->flags |= fd == 0 ? UV_HANDLE_READABLE : UV_HANDLE_WRITABLE;

    return 0;
}

int uv_tty_set_mode(uv_tty_t *tty, uv_tty_mode_t mode)
{
    tty->mode = mode;

    return 0;
}

int uv_tty_reset_mode(void) { return 0; }

int uv_tty_get_winsize(uv_tty_t *tty, int *width, int *height)
{
    dos64_video_mode mode;

    (void)tty;

    if(dos64_video_get_mode(&mode) < 0 || mode.columns == 0) return UV_ENOTSUP;

    *width  = mode.columns;
    *height = mode.rows;

    return 0;
}

uv_handle_type uv_guess_handle(uv_file file)
{
    if(file < 0) return UV_UNKNOWN_HANDLE;

    if(dos64_is_console(file)) return UV_TTY;

    if(uv__dos64_pipe_end(file) >= 0) return UV_NAMED_PIPE;

    return UV_FILE;
}

int uv_fileno(const uv_handle_t *handle, uv_os_fd_t *fd)
{
    switch(handle->type)
    {
        case UV_NAMED_PIPE:
        case UV_TTY:
        case UV_TCP:
            if(((const uv_stream_t *)handle)->fd < 0) return UV_EBADF;

            *fd = ((const uv_stream_t *)handle)->fd;
            return 0;
        default:
            return UV_EINVAL;
    }
}

int uv_is_readable(const uv_stream_t *stream) { return (stream->flags & UV_HANDLE_READABLE) != 0; }

int uv_is_writable(const uv_stream_t *stream) { return (stream->flags & UV_HANDLE_WRITABLE) != 0; }

int uv_stream_set_blocking(uv_stream_t *handle, int blocking)
{
    (void)handle;
    (void)blocking;

    return 0;
}

// ----- Reading

int uv__read_start(uv_stream_t *stream, uv_alloc_cb alloc_cb, uv_read_cb read_cb)
{
    // Reading the console waits for a key, which DOS64's loop cannot.
    if(dos64_is_console(stream->fd)) return UV_ENOTSUP;

    stream->flags |= UV_HANDLE_READING;
    stream->alloc_cb = alloc_cb;
    stream->read_cb  = read_cb;

    if(uv__queue_empty(&stream->reading_queue))
        uv__queue_insert_tail(&stream->loop->reading_handles, &stream->reading_queue);

    uv__handle_start(stream);

    return 0;
}

int uv_read_stop(uv_stream_t *stream)
{
    if(!(stream->flags & UV_HANDLE_READING)) return 0;

    stream->flags &= ~UV_HANDLE_READING;
    stream->read_cb  = NULL;
    stream->alloc_cb = NULL;

    if(!uv__queue_empty(&stream->reading_queue))
    {
        uv__queue_remove(&stream->reading_queue);
        uv__queue_init(&stream->reading_queue);
    }

    uv__handle_stop(stream);

    return 0;
}

int uv__dos64_run_reads(uv_loop_t *loop)
{
    struct uv__queue queue;
    int              ran = 0;

    uv__queue_move(&loop->reading_handles, &queue);

    while(!uv__queue_empty(&queue))
    {
        struct uv__queue *q      = uv__queue_head(&queue);
        uv_stream_t      *stream = uv__queue_data(q, uv_stream_t, reading_queue);
        uv_buf_t          buf    = uv_buf_init(NULL, 0);
        int64_t           read;

        uv__queue_remove(q);
        uv__queue_insert_tail(&loop->reading_handles, q);

        stream->alloc_cb((uv_handle_t *)stream, 64 * 1024, &buf);

        if(!(stream->flags & UV_HANDLE_READING)) continue;

        if(buf.base == NULL || buf.len == 0)
        {
            stream->read_cb(stream, UV_ENOBUFS, &buf);
            ran++;
            continue;
        }

        uv__dos64_pipe_prepare(stream->fd);
        read = dos64_read(stream->fd, buf.base, buf.len);
        uv__dos64_pipe_read(stream->fd);

        if(read > 0)
            stream->read_cb(stream, (ssize_t)read, &buf);
        else if(read == 0)
        {
            uv_read_cb read_cb = stream->read_cb;

            stream->flags |= UV_HANDLE_READ_EOF;
            uv_read_stop(stream);
            read_cb(stream, UV_EOF, &buf);
        }
        else
            stream->read_cb(stream, uv__dos64_error(read), &buf);

        ran++;
    }

    return ran;
}

// ----- Writing

/** Writes @p length bytes; to the console, LF becomes CR LF. */
static int write_all(int fd, const char *data, size_t length)
{
    int console = dos64_is_console(fd);

    while(length)
    {
        size_t  part = length;
        int64_t written;

        if(console)
        {
            const char *lf = memchr(data, '\n', length);

            if(lf == data)
            {
                written = dos64_write(fd, "\r\n", 2);

                if(written < 0) return uv__dos64_error(written);

                data++;
                length--;
                continue;
            }

            if(lf) part = (size_t)(lf - data);
        }

        written = dos64_write(fd, data, part);

        if(written < 0) return uv__dos64_error(written);

        if(written == 0) return UV_EIO;

        data += written;
        length -= (size_t)written;
    }

    return 0;
}

int uv_try_write(uv_stream_t *handle, const uv_buf_t bufs[], unsigned int nbufs)
{
    size_t total = 0;

    uv__dos64_pipe_prepare(handle->fd);

    for(unsigned int i = 0; i < nbufs; i++)
    {
        int error = write_all(handle->fd, bufs[i].base, bufs[i].len);

        if(error) return error;

        total += bufs[i].len;
    }

    return (int)total;
}

int uv_write2(uv_write_t *req, uv_stream_t *handle, const uv_buf_t bufs[], unsigned int nbufs, uv_stream_t *send_handle,
              uv_write_cb cb)
{
    int error = 0;

    if(send_handle) return UV_EINVAL;

    if(!(handle->flags & UV_HANDLE_WRITABLE)) return UV_EPIPE;

    uv__req_init(handle->loop, req, UV_WRITE);
    req->cb          = cb;
    req->handle      = handle;
    req->send_handle = NULL;

    uv__dos64_pipe_prepare(handle->fd);

    for(unsigned int i = 0; i < nbufs && !error; i++) error = write_all(handle->fd, bufs[i].base, bufs[i].len);

    req->dos64_status = error;
    uv__dos64_complete(handle->loop, (uv_req_t *)req);

    return 0;
}

int uv_write(uv_write_t *req, uv_stream_t *handle, const uv_buf_t bufs[], unsigned int nbufs, uv_write_cb cb)
{ return uv_write2(req, handle, bufs, nbufs, NULL, cb); }

int uv_shutdown(uv_shutdown_t *req, uv_stream_t *stream, uv_shutdown_cb cb)
{
    if(!(stream->flags & UV_HANDLE_WRITABLE)) return UV_ENOTCONN;

    uv__req_init(stream->loop, req, UV_SHUTDOWN);
    req->handle       = stream;
    req->cb           = cb;
    req->dos64_status = 0;
    stream->flags |= UV_HANDLE_SHUT;
    uv__dos64_complete(stream->loop, (uv_req_t *)req);

    return 0;
}