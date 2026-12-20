// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pipe.h
 * @brief Pipes between the threads of a program (D253).
 *
 * A program that other systems run as several processes joined by pipes or sockets, as rsync's sender and receiver,
 * runs those roles on DOS64 as threads of one program, which are cooperative (C11's <threads.h>): one runs until it
 * waits. A pipe joins two of them: bytes written at one end are read at the other, in order. A read from an empty
 * pipe and a write to a full one do not block the program: they let its other threads run until there are bytes, or
 * room. Each direction of a conversation takes a pipe of its own.
 */

#ifndef DOS64_PIPE_H
#define DOS64_PIPE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct dos64_pipe dos64_pipe;

    /** Makes a pipe that holds @p capacity bytes, 64 KiB when it is 0. NULL without memory. */
    dos64_pipe *dos64_pipe_open(size_t capacity);

    /**
     * Reads up to @p size bytes: what waits, at least one byte, letting the other threads run while the pipe is empty.
     * Returns how many, or 0 once the writing end is closed and everything written was read.
     */
    int64_t dos64_pipe_read(dos64_pipe *pipe, void *buffer, size_t size);

    /** Reads exactly @p size bytes, waiting for them; returns fewer only when the writing end closed first. */
    int64_t dos64_pipe_read_all(dos64_pipe *pipe, void *buffer, size_t size);

    /**
     * Writes @p size bytes, letting the other threads run while the pipe is full. Returns how many it wrote: fewer
     * than @p size only when the reading end is closed, after which nothing more is taken.
     */
    int64_t dos64_pipe_write(dos64_pipe *pipe, const void *buffer, size_t size);

    /** The bytes that can be read now without waiting. */
    size_t dos64_pipe_waiting(dos64_pipe *pipe);

    /** The bytes that can be written now without waiting; 0 when the reading end is closed. */
    size_t dos64_pipe_room(dos64_pipe *pipe);

    /** True once the writing end is closed and nothing is left to read. */
    bool dos64_pipe_ended(dos64_pipe *pipe);

    /** Closes the writing end: readers get what is left, then the end. */
    void dos64_pipe_close_write(dos64_pipe *pipe);

    /** Closes the reading end: what waits is dropped, and writers are told. */
    void dos64_pipe_close_read(dos64_pipe *pipe);

    // The pipe's memory is freed when both its ends are closed.

#ifdef __cplusplus
}
#endif

#endif