// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pipe.c
 * @brief Pipes between the threads of a program (D253): a ring of bytes behind a mutex and two conditions.
 *
 * The waits are C11's condition variables, which on DOS64 let the program's other threads run, as its threads are
 * cooperative (D084); the same code is right with preemptive threads, as the host's unit tests run it.
 */

#include <dos64/pipe.h>

#include <stdlib.h>
#include <string.h>
#include <threads.h>

struct dos64_pipe
{
    mtx_t    lock;
    cnd_t    readable;  ///< Bytes came, or the writing end closed.
    cnd_t    writable;  ///< Room came, or the reading end closed.
    uint8_t *data;
    size_t   capacity, head, count;
    bool     read_closed, write_closed;
};

dos64_pipe *dos64_pipe_open(size_t capacity)
{
    if(!capacity) capacity = 64 * 1024;

    dos64_pipe *p = calloc(1, sizeof(*p));

    if(!p) return NULL;

    p->data     = malloc(capacity);
    p->capacity = capacity;

    if(!p->data || mtx_init(&p->lock, mtx_plain) != thrd_success)
    {
        free(p->data);
        free(p);
        return NULL;
    }

    if(cnd_init(&p->readable) != thrd_success)
    {
        mtx_destroy(&p->lock);
        free(p->data);
        free(p);
        return NULL;
    }

    if(cnd_init(&p->writable) != thrd_success)
    {
        cnd_destroy(&p->readable);
        mtx_destroy(&p->lock);
        free(p->data);
        free(p);
        return NULL;
    }

    return p;
}

/** Takes up to @p size bytes out of the ring, with the lock held. */
static size_t take(dos64_pipe *p, uint8_t *out, size_t size)
{
    size_t n     = size < p->count ? size : p->count;
    size_t first = p->capacity - p->head < n ? p->capacity - p->head : n;

    memcpy(out, p->data + p->head, first);
    memcpy(out + first, p->data, n - first);
    p->head = (p->head + n) % p->capacity;
    p->count -= n;

    return n;
}

/** Puts up to @p size bytes into the ring, with the lock held. */
static size_t put(dos64_pipe *p, const uint8_t *in, size_t size)
{
    size_t room  = p->capacity - p->count;
    size_t n     = size < room ? size : room;
    size_t tail  = (p->head + p->count) % p->capacity;
    size_t first = p->capacity - tail < n ? p->capacity - tail : n;

    memcpy(p->data + tail, in, first);
    memcpy(p->data, in + first, n - first);
    p->count += n;

    return n;
}

static int64_t read_bytes(dos64_pipe *p, void *buffer, size_t size, bool all)
{
    uint8_t *out  = buffer;
    size_t   done = 0;

    if(!size) return 0;

    mtx_lock(&p->lock);

    while(done < size)
    {
        while(!p->count && !p->write_closed && !p->read_closed) cnd_wait(&p->readable, &p->lock);

        if(!p->count) break;

        done += take(p, out + done, size - done);
        cnd_broadcast(&p->writable);

        if(!all) break;
    }

    mtx_unlock(&p->lock);

    return (int64_t)done;
}

int64_t dos64_pipe_read(dos64_pipe *pipe, void *buffer, size_t size) { return read_bytes(pipe, buffer, size, false); }

int64_t dos64_pipe_read_all(dos64_pipe *pipe, void *buffer, size_t size)
{ return read_bytes(pipe, buffer, size, true); }

int64_t dos64_pipe_write(dos64_pipe *pipe, const void *buffer, size_t size)
{
    const uint8_t *in   = buffer;
    size_t         done = 0;

    mtx_lock(&pipe->lock);

    while(done < size && !pipe->read_closed && !pipe->write_closed)
    {
        while(pipe->count == pipe->capacity && !pipe->read_closed) cnd_wait(&pipe->writable, &pipe->lock);

        if(pipe->read_closed) break;

        done += put(pipe, in + done, size - done);
        cnd_broadcast(&pipe->readable);
    }

    mtx_unlock(&pipe->lock);

    return (int64_t)done;
}

size_t dos64_pipe_waiting(dos64_pipe *pipe)
{
    mtx_lock(&pipe->lock);

    size_t count = pipe->count;

    mtx_unlock(&pipe->lock);

    return count;
}

size_t dos64_pipe_room(dos64_pipe *pipe)
{
    mtx_lock(&pipe->lock);

    size_t room = pipe->read_closed ? 0 : pipe->capacity - pipe->count;

    mtx_unlock(&pipe->lock);

    return room;
}

bool dos64_pipe_ended(dos64_pipe *pipe)
{
    mtx_lock(&pipe->lock);

    bool ended = pipe->write_closed && !pipe->count;

    mtx_unlock(&pipe->lock);

    return ended;
}

/** Closes an end, and frees the pipe once both are closed. */
static void close_end(dos64_pipe *p, bool reading)
{
    mtx_lock(&p->lock);

    if(reading)
    {
        p->read_closed = true;
        p->count       = 0;
    }
    else
        p->write_closed = true;

    bool both = p->read_closed && p->write_closed;

    cnd_broadcast(&p->readable);
    cnd_broadcast(&p->writable);
    mtx_unlock(&p->lock);

    if(!both) return;

    cnd_destroy(&p->writable);
    cnd_destroy(&p->readable);
    mtx_destroy(&p->lock);
    free(p->data);
    free(p);
}

void dos64_pipe_close_write(dos64_pipe *pipe) { close_end(pipe, false); }

void dos64_pipe_close_read(dos64_pipe *pipe) { close_end(pipe, true); }