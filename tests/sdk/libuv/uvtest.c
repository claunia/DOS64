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
 * @file uvtest.c
 * @brief Checks libuv's DOS64 layer (D120), as CMake uses it: the loop, timers, processes, pipes and files, and the
 *        environment children inherit from dos64_setenv() (D122).
 *
 * Built with the SDK, with libuv from CMake's tree. Children are COMMAND.COM and SORT, which are on every image. It
 * reports on AUX: "UVTEST.EXE: all passed" or the mask of failed checks, which is also its exit code.
 */

#include <dos64/dos64.h>
#include <dos64/stdlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <uv.h>

#define AUX 3

static void report(int failed)
{
    char line[64];
    int  n = failed ? snprintf(line, sizeof(line), "UVTEST.EXE: failed 0x%08x\r\n", failed)
                    : snprintf(line, sizeof(line), "UVTEST.EXE: all passed\r\n");

    dos64_write(AUX, line, (size_t)n);
}

static const char *shell(void)
{
    const char *comspec = getenv("COMSPEC");

    return comspec && *comspec ? comspec : "C:\\COMMAND.COM";
}

// ----- Timers, idle and async handles

static int timer_ticks, idle_ticks, async_calls;

static void on_timer(uv_timer_t *timer)
{
    if(++timer_ticks == 3) uv_close((uv_handle_t *)timer, NULL);
}

static void on_idle(uv_idle_t *idle)
{
    idle_ticks++;
    uv_close((uv_handle_t *)idle, NULL);
}

static void on_async(uv_async_t *async)
{
    async_calls++;
    uv_close((uv_handle_t *)async, NULL);
}

/** A repeating timer fires three times, an idle handle runs, and an async send calls back. */
static int timers_and_handles(void)
{
    uv_loop_t  loop;
    uv_timer_t timer;
    uv_idle_t  idle;
    uv_async_t async;
    uint64_t   start;

    if(uv_loop_init(&loop) != 0) return 0;

    uv_timer_init(&loop, &timer);
    uv_timer_start(&timer, on_timer, 20, 20);
    uv_idle_init(&loop, &idle);
    uv_idle_start(&idle, on_idle);
    uv_async_init(&loop, &async, on_async);
    uv_async_send(&async);
    start = uv_now(&loop);
    uv_run(&loop, UV_RUN_DEFAULT);

    int ok = timer_ticks == 3 && idle_ticks == 1 && async_calls == 1 && uv_now(&loop) - start >= 55;

    return uv_loop_close(&loop) == 0 && ok;
}

// ----- Processes and pipes

typedef struct
{
    char    text[512];
    size_t  length;
    int     eof;
    int64_t status;
    int     exited;
} capture;

static void on_alloc(uv_handle_t *handle, size_t suggested, uv_buf_t *buf)
{
    static char buffer[4096];

    (void)handle;
    (void)suggested;
    *buf = uv_buf_init(buffer, sizeof(buffer));
}

static void on_read(uv_stream_t *stream, ssize_t nread, const uv_buf_t *buf)
{
    capture *out = stream->data;

    if(nread > 0)
    {
        size_t room = sizeof(out->text) - 1 - out->length;
        size_t n    = (size_t)nread < room ? (size_t)nread : room;

        memcpy(out->text + out->length, buf->base, n);
        out->length += n;
        out->text[out->length] = '\0';
    }
    else if(nread == UV_EOF)
    {
        out->eof = 1;
        uv_close((uv_handle_t *)stream, NULL);
    }
}

static void on_exit(uv_process_t *process, int64_t status, int signal)
{
    capture *out = process->data;

    (void)signal;
    out->status = status;
    out->exited = 1;
    uv_close((uv_handle_t *)process, NULL);
}

/** Runs @p args with its output in a pipe of its own, as UV_CREATE_PIPE makes it, in @p cwd when not NULL. */
static int run_captured(char **args, const char *cwd, capture *out)
{
    uv_loop_t            loop;
    uv_process_t         process;
    uv_pipe_t            output;
    uv_process_options_t options = {0};
    uv_stdio_container_t stdio[3];
    int                  result;

    memset(out, 0, sizeof(*out));
    uv_loop_init(&loop);
    uv_pipe_init(&loop, &output, 0);
    output.data  = out;
    process.data = out;

    stdio[0].flags       = UV_IGNORE;
    stdio[1].flags       = UV_CREATE_PIPE | UV_WRITABLE_PIPE;
    stdio[1].data.stream = (uv_stream_t *)&output;
    stdio[2].flags       = UV_INHERIT_FD;
    stdio[2].data.fd     = 2;
    options.file         = args[0];
    options.args         = args;
    options.cwd          = cwd;
    options.exit_cb      = on_exit;
    options.stdio        = stdio;
    options.stdio_count  = 3;

    result = uv_spawn(&loop, &process, &options);

    if(result == 0)
        uv_read_start((uv_stream_t *)&output, on_alloc, on_read);
    else
    {
        uv_close((uv_handle_t *)&process, NULL);
        uv_close((uv_handle_t *)&output, NULL);
    }

    uv_run(&loop, UV_RUN_DEFAULT);
    uv_loop_close(&loop);

    return result;
}

/** A child's output comes through a pipe, to its end, with its exit code. */
static int spawn_output(void)
{
    char   *args[] = {(char *)shell(), "/C", "echo hello from the child", NULL};
    capture out;

    return run_captured(args, NULL, &out) == 0 && out.eof && out.exited && out.status == 0 &&
           strstr(out.text, "hello from the child") != NULL;
}

/** A child's exit code reaches the exit callback. */
static int spawn_status(void)
{
    char   *args[] = {(char *)shell(), "/C", "exit 3", NULL};
    capture out;

    return run_captured(args, NULL, &out) == 0 && out.exited && out.status == 3;
}

/** A program that is not there is UV_ENOENT. */
static int spawn_missing(void)
{
    char   *args[] = {"NOSUCH42", NULL};
    capture out;

    return run_captured(args, NULL, &out) == UV_ENOENT;
}

/** A child runs in the directory asked for, and the parent stays where it was. */
static int spawn_directory(void)
{
    char    before[260], after[260];
    size_t  size_before = sizeof(before), size_after = sizeof(after);
    char   *args[] = {(char *)shell(), "/C", "cd", NULL};
    capture out;

    if(uv_cwd(before, &size_before) != 0) return 0;

    int ok = run_captured(args, "C:\\DOS64", &out) == 0 && strstr(out.text, "C:\\DOS64") != NULL;

    return uv_cwd(after, &size_after) == 0 && ok && strcmp(before, after) == 0;
}

/** Two programs in a chain, as CMake's process chains: one writes a pipe of uv_pipe(), SORT reads it. */
static int pipeline(void)
{
    uv_loop_t            loop;
    uv_process_t         first, second;
    uv_pipe_t            output;
    uv_file              fds[2];
    uv_process_options_t options = {0};
    uv_stdio_container_t stdio[3];
    capture              out = {0}, ignored = {0};
    char                *echo[] = {(char *)shell(), "/C", "echo cherry^echo apple^echo banana", NULL};
    char                *sort[] = {"SORT", NULL};
    int                  ok;

    if(uv_pipe(fds, 0, 0) != 0) return 0;

    uv_loop_init(&loop);
    first.data  = &ignored;
    second.data = &out;
    output.data = &out;

    stdio[0].flags      = UV_IGNORE;
    stdio[1].flags      = UV_INHERIT_FD;
    stdio[1].data.fd    = fds[1];
    stdio[2].flags      = UV_INHERIT_FD;
    stdio[2].data.fd    = 2;
    options.file        = echo[0];
    options.args        = echo;
    options.exit_cb     = on_exit;
    options.stdio       = stdio;
    options.stdio_count = 3;
    ok                  = uv_spawn(&loop, &first, &options) == 0;

    uv_pipe_init(&loop, &output, 0);
    stdio[0].flags       = UV_INHERIT_FD;
    stdio[0].data.fd     = fds[0];
    stdio[1].flags       = UV_CREATE_PIPE | UV_WRITABLE_PIPE;
    stdio[1].data.stream = (uv_stream_t *)&output;
    options.file         = sort[0];
    options.args         = sort;
    ok                   = ok && uv_spawn(&loop, &second, &options) == 0;

    if(ok) uv_read_start((uv_stream_t *)&output, on_alloc, on_read);

    {
        uv_fs_t req;

        uv_fs_close(&loop, &req, fds[0], NULL);
        uv_fs_close(&loop, &req, fds[1], NULL);
    }

    uv_run(&loop, UV_RUN_DEFAULT);
    uv_loop_close(&loop);

    const char *apple = strstr(out.text, "apple"), *banana = strstr(out.text, "banana");
    const char *cherry = strstr(out.text, "cherry");

    return ok && out.eof && apple && banana && cherry && apple < banana && banana < cherry;
}

/** A variable dos64_setenv() sets is getenv()'s and a child's, and goes when it is removed (D122). */
static int environment(void)
{
    char   *args[] = {(char *)shell(), "/C", "echo [%UVTEST_VAR%]", NULL};
    capture out;
    int     ok;

    if(dos64_setenv("UVTEST_VAR", "inherited") != 0) return 0;

    ok = getenv("UVTEST_VAR") && strcmp(getenv("UVTEST_VAR"), "inherited") == 0 && getenv("uvtest_var") == NULL;
    ok = ok && run_captured(args, NULL, &out) == 0 && strstr(out.text, "[inherited]") != NULL;
    ok = ok && dos64_setenv("uvtest_var", NULL) == 0 && getenv("UVTEST_VAR") == NULL;

    return ok;
}

// ----- Files

/** Files and directories are made, read, found and removed. */
static int files(void)
{
    uv_loop_t loop;
    uv_fs_t   req;
    char      data[] = "libuv on DOS64", back[32] = {0};
    uv_buf_t  buf;
    int       ok = 1, fd;

    uv_loop_init(&loop);

    ok = ok && uv_fs_mkdir(&loop, &req, "UVTEST.DIR", 0755, NULL) == 0;
    uv_fs_req_cleanup(&req);
    ok = ok && uv_fs_mkdir(&loop, &req, "UVTEST.DIR", 0755, NULL) == UV_EEXIST;
    uv_fs_req_cleanup(&req);

    fd = uv_fs_open(&loop, &req, "UVTEST.DIR\\FILE.TXT", UV_FS_O_CREAT | UV_FS_O_TRUNC | UV_FS_O_RDWR, 0644, NULL);
    uv_fs_req_cleanup(&req);
    ok = ok && fd >= 0;

    buf = uv_buf_init(data, (unsigned)strlen(data));
    ok  = ok && uv_fs_write(&loop, &req, fd, &buf, 1, 0, NULL) == (int)strlen(data);
    uv_fs_req_cleanup(&req);
    buf = uv_buf_init(back, sizeof(back) - 1);
    ok  = ok && uv_fs_read(&loop, &req, fd, &buf, 1, 0, NULL) == (int)strlen(data) && strcmp(back, data) == 0;
    uv_fs_req_cleanup(&req);
    uv_fs_close(&loop, &req, fd, NULL);
    uv_fs_req_cleanup(&req);

    ok = ok && uv_fs_stat(&loop, &req, "UVTEST.DIR\\FILE.TXT", NULL) == 0 && req.statbuf.st_size == strlen(data) &&
         (req.statbuf.st_mode & 0170000) == 0100000;
    uv_fs_req_cleanup(&req);
    ok = ok && uv_fs_stat(&loop, &req, "UVTEST.DIR", NULL) == 0 && (req.statbuf.st_mode & 0170000) == 0040000;
    uv_fs_req_cleanup(&req);
    ok = ok && uv_fs_realpath(&loop, &req, "UVTEST.DIR", NULL) == 0 && req.ptr != NULL &&
         strstr((char *)req.ptr, "UVTEST.DIR") != NULL && ((char *)req.ptr)[1] == ':';
    uv_fs_req_cleanup(&req);
    ok = ok && uv_fs_symlink(&loop, &req, "A", "B", 0, NULL) == UV_ENOTSUP;
    uv_fs_req_cleanup(&req);

    ok = ok && uv_fs_unlink(&loop, &req, "UVTEST.DIR\\FILE.TXT", NULL) == 0;
    uv_fs_req_cleanup(&req);
    ok = ok && uv_fs_stat(&loop, &req, "UVTEST.DIR\\FILE.TXT", NULL) == UV_ENOENT;
    uv_fs_req_cleanup(&req);
    ok = ok && uv_fs_rmdir(&loop, &req, "UVTEST.DIR", NULL) == 0;
    uv_fs_req_cleanup(&req);

    uv_loop_close(&loop);

    return ok;
}

int main(void)
{
    static int (*const checks[])(void) = {timers_and_handles, spawn_output, spawn_status, spawn_missing,
                                          spawn_directory,    pipeline,     files,        environment};
    int failed                         = 0;

    for(size_t i = 0; i < sizeof(checks) / sizeof(checks[0]); i++)
    {
        int ok = checks[i]();

        printf("check %u: %s\n", (unsigned)i, ok ? "passed" : "FAILED");

        if(!ok) failed |= 1 << i;
    }

    report(failed);

    return failed;
}