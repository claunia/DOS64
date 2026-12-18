// SPDX-License-Identifier: MIT
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the MIT license, as libuv is; see third_party/cmake/Utilities/cmlibuv/LICENSE.
 */
/**
 * @file internal.h
 * @brief What the files of libuv's DOS64 layer share.
 */

#ifndef UV_DOS64_INTERNAL_H
#define UV_DOS64_INTERNAL_H

#include <dos64/dos64.h>

#include "uv-common.h"

/** A DOS64 error, a negative result, as a UV_E* error. */
int uv__dos64_error(int64_t result);

/**
 * Makes @p path the current directory and, when it names one, its drive the current drive: DOS64's CHDIR changes a
 * drive's directory only, as DOS's did.
 */
int64_t uv__dos64_chdir(const char *path);

/** Closes @p fd, a DOS64 handle; the file of a pipe goes with the last of its ends. */
void uv__dos64_close(int fd);

/** 1 when @p fd is the end of a pipe that is read, 0 for the end that is written, -1 for no pipe. */
int uv__dos64_pipe_end(int fd);

/** Puts the position of @p fd, if it is a pipe's end, where it reads or writes next. */
void uv__dos64_pipe_prepare(int fd);

/** Keeps how far @p fd, if it is the end of a pipe that is read, was read. */
void uv__dos64_pipe_read(int fd);

/** Makes a pipe, a temporary file: fds[0] reads what fds[1] writes. */
int uv__dos64_make_pipe(int fds[2]);

void uv__stream_init(uv_loop_t *loop, uv_stream_t *stream, uv_handle_type type);
void uv__stream_close(uv_stream_t *stream);
void uv__process_close(uv_process_t *process);
void uv__signal_close(uv_signal_t *handle);

/** Raises SIGINT for the loop's signal handles, as Ctrl-C does. */
void uv__dos64_interrupt(void);

/** Puts a request that is done in its loop's queue, for its callback. */
void uv__dos64_complete(uv_loop_t *loop, uv_req_t *req);

/** The work of one pass of the loop; each returns how many callbacks it made. */
int uv__dos64_run_pending(uv_loop_t *loop);
int uv__dos64_run_reads(uv_loop_t *loop);
int uv__dos64_run_processes(uv_loop_t *loop);
int uv__dos64_run_signals(uv_loop_t *loop);

#endif