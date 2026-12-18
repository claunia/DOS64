// SPDX-License-Identifier: MIT
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the MIT license, as libuv is; see third_party/cmake/Utilities/cmlibuv/LICENSE.
 */
/**
 * @file process.c
 * @brief libuv's processes and signals on DOS64.
 *
 * DOS64's EXEC runs a program to its end (D120): uv_spawn() runs it with its standard handles redirected as asked,
 * in its working directory, and puts back the parent's handles and current directory, which is the system's. The
 * process has then ended: its exit is called back from the loop. A program is found as COMMAND.COM finds it, with
 * .EXE or .COM added; a batch file runs with COMSPEC /C. Ctrl-C is SIGINT: it reaches the loop's signal handles
 * whether it ended a child or came while the parent ran.
 */

#include <signal.h>
#include <stdlib.h>
#include <string.h>

#include "internal.h"

static int is_file(const char *path)
{
    int64_t attributes = dos64_get_attributes(path);

    return attributes >= 0 && !(attributes & DOS64_ATTR_DIRECTORY);
}

/** @p path, or with an extension added, when it is a program or a batch file; in @p found. */
static int program_at(const char *path, char *found, size_t size)
{
    static const char *const extensions[] = {".EXE", ".COM", ".BAT", ".BTM"};
    dos64_path_parts         parts;

    dos64_split_path(path, &parts);

    if(parts.extension[0])
    {
        if(!is_file(path) || strlen(path) >= size) return 0;

        strcpy(found, path);
        return 1;
    }

    for(size_t i = 0; i < sizeof(extensions) / sizeof(extensions[0]); i++)
    {
        if(strlen(path) + strlen(extensions[i]) >= size) return 0;

        strcpy(found, path);
        strcat(found, extensions[i]);

        if(is_file(found)) return 1;
    }

    return 0;
}

/** Finds the program @p name where it is named, else in the current directory and along PATH. */
static int find_program(const char *name, char *found, size_t size)
{
    const char *path;

    if(strpbrk(name, "\\/:")) return program_at(name, found, size);

    if(program_at(name, found, size)) return 1;

    for(path = getenv("PATH"); path && *path;)
    {
        size_t length = strcspn(path, ";");
        char   candidate[1024];

        if(length > 0 && length + strlen(name) + 2 < sizeof(candidate))
        {
            memcpy(candidate, path, length);

            if(candidate[length - 1] != '\\' && candidate[length - 1] != '/' && candidate[length - 1] != ':')
                candidate[length++] = '\\';

            strcpy(candidate + length, name);

            if(program_at(candidate, found, size)) return 1;
        }

        path += length;

        if(*path == ';') path++;
    }

    return 0;
}

/** Adds @p argument to the command line @p line, quoted as DOS64's C library splits it. */
static char *append_argument(char *line, size_t *length, const char *argument)
{
    size_t size  = strlen(argument);
    int    quote = size == 0 || strpbrk(argument, " \t\"") != NULL;
    char  *grown = uv__realloc(line, *length + 2 * size + 4);

    if(grown == NULL)
    {
        uv__free(line);
        return NULL;
    }

    line = grown;

    if(*length) line[(*length)++] = ' ';

    if(quote) line[(*length)++] = '"';

    for(size_t i = 0; i < size; i++)
    {
        if(argument[i] == '"') line[(*length)++] = '"';

        line[(*length)++] = argument[i];
    }

    if(quote) line[(*length)++] = '"';

    line[*length] = '\0';

    return line;
}

/** The environment block of @p env: its strings, each ended by a zero, then an empty one. */
static char *environment_block(char **env)
{
    size_t size = 1, at = 0;
    char  *block;

    for(char **variable = env; *variable; variable++) size += strlen(*variable) + 1;

    block = uv__malloc(size);

    if(block == NULL) return NULL;

    for(char **variable = env; *variable; variable++)
    {
        size_t length = strlen(*variable) + 1;

        memcpy(block + at, *variable, length);
        at += length;
    }

    block[at] = '\0';

    return block;
}

static int64_t process_counter;

int uv_spawn(uv_loop_t *loop, uv_process_t *process, const uv_process_options_t *options)
{
    char    program[1024], directory[1024], *line = NULL, *block = NULL;
    size_t  length = 0;
    int     have_directory, batch, error = 0;
    int64_t saved[3] = {-1, -1, -1}, opened[3] = {-1, -1, -1}, result = 0;
    int     child_ends[3] = {-1, -1, -1};

    uv__handle_init(loop, (uv_handle_t *)process, UV_PROCESS);
    uv__queue_init(&process->queue);
    process->exit_cb     = options->exit_cb;
    process->pid         = 0;
    process->ended       = 0;
    process->exit_status = 0;
    process->term_signal = 0;

    if(options->file == NULL || options->args == NULL) return UV_EINVAL;

    if(!find_program(options->file, program, sizeof(program))) return UV_ENOENT;

    // A batch file is COMMAND.COM's to run.
    {
        dos64_path_parts parts;

        dos64_split_path(program, &parts);
        batch = !dos64_stricmp(parts.extension, ".BAT") || !dos64_stricmp(parts.extension, ".BTM");
    }

    line = uv__strdup("");

    if(batch && line)
    {
        const char *shell = getenv("COMSPEC");

        line = append_argument(line, &length, "/C");

        if(line) line = append_argument(line, &length, program);

        strcpy(program, shell && *shell ? shell : "C:\\COMMAND.COM");
    }

    for(char **argument = options->args + 1; line && *argument; argument++)
        line = append_argument(line, &length, *argument);

    if(line == NULL) return UV_ENOMEM;

    if(options->env)
    {
        block = environment_block(options->env);

        if(block == NULL)
        {
            uv__free(line);
            return UV_ENOMEM;
        }
    }

    // The child's standard handles: ignored ones read and write NUL, and new pipes give the child one end and the
    // parent's stream the other.
    for(int i = 0; i < 3 && i < options->stdio_count && !error; i++)
    {
        const uv_stdio_container_t *stdio = &options->stdio[i];
        int                         fd    = -1;

        if(stdio->flags & UV_CREATE_PIPE)
        {
            int fds[2];

            error = uv__dos64_make_pipe(fds);

            if(error) break;

            uv__stream_init(loop, stdio->data.stream, UV_NAMED_PIPE);
            uv_pipe_open((uv_pipe_t *)stdio->data.stream, i == 0 ? fds[1] : fds[0]);
            fd = child_ends[i] = i == 0 ? fds[0] : fds[1];
        }
        else if(stdio->flags & UV_INHERIT_FD)
            fd = stdio->data.fd;
        else if(stdio->flags & UV_INHERIT_STREAM)
            fd = stdio->data.stream->fd;
        else
        {
            opened[i] = dos64_open("NUL", i == 0 ? DOS64_OPEN_READ : DOS64_OPEN_WRITE, 0);

            if(opened[i] < 0)
            {
                error = uv__dos64_error(opened[i]);
                break;
            }

            fd = (int)opened[i];
        }

        if(fd == i) continue;

        uv__dos64_pipe_prepare(fd);
        saved[i] = dos64_duplicate(i);

        if(saved[i] < 0 || dos64_redirect(fd, i) < 0) error = UV_EBADF;
    }

    have_directory = dos64_getcwd(0, directory, sizeof(directory)) >= 0;

    if(!error && options->cwd)
    {
        int64_t changed = uv__dos64_chdir(options->cwd);

        if(changed < 0) error = uv__dos64_error(changed);
    }

    if(!error)
    {
        result = dos64_exec(program, line, block, 0);

        if(result < 0) error = uv__dos64_error(result);
    }

    if(have_directory) uv__dos64_chdir(directory);

    for(int i = 0; i < 3; i++)
        if(saved[i] >= 0)
        {
            dos64_redirect(saved[i], i);
            dos64_close(saved[i]);
        }

    // What a child read of a pipe is read; the ends it had are its alone.
    for(int i = 0; i < 3 && i < options->stdio_count; i++)
    {
        const uv_stdio_container_t *stdio = &options->stdio[i];

        if(i == 0 && (stdio->flags & (UV_INHERIT_FD | UV_INHERIT_STREAM)))
            uv__dos64_pipe_read(stdio->flags & UV_INHERIT_FD ? stdio->data.fd : stdio->data.stream->fd);

        if(opened[i] >= 0) dos64_close(opened[i]);

        if(child_ends[i] >= 0) uv__dos64_close(child_ends[i]);
    }

    uv__free(line);
    uv__free(block);

    if(error) return error;

    int ending = (int)((result >> 8) & 0xFF);

    process->pid         = (int)++process_counter;
    process->exit_status = result & 0xFF;
    process->term_signal = ending == DOS64_ENDED_CTRL_C     ? SIGINT
                           : ending == DOS64_ENDED_FAULT    ? SIGSEGV
                           : ending == DOS64_ENDED_CRITICAL ? SIGABRT
                                                            : 0;
    process->ended       = 1;

    // As elsewhere the whole of a console's programs gets it, Ctrl-C that ended the child reaches the parent too.
    if(ending == DOS64_ENDED_CTRL_C) uv__dos64_interrupt();

    uv__queue_insert_tail(&loop->process_handles, &process->queue);
    uv__handle_start(process);

    return 0;
}

int uv__dos64_run_processes(uv_loop_t *loop)
{
    int ran = 0;

    while(!uv__queue_empty(&loop->process_handles))
    {
        struct uv__queue *q       = uv__queue_head(&loop->process_handles);
        uv_process_t     *process = uv__queue_data(q, uv_process_t, queue);

        uv__queue_remove(q);
        uv__queue_init(q);
        uv__handle_stop(process);

        if(process->exit_cb) process->exit_cb(process, process->exit_status, process->term_signal);

        ran++;
    }

    return ran;
}

void uv__process_close(uv_process_t *process)
{
    if(!uv__queue_empty(&process->queue))
    {
        uv__queue_remove(&process->queue);
        uv__queue_init(&process->queue);
    }

    uv__handle_stop(process);
}

int uv_process_kill(uv_process_t *process, int signum)
{
    (void)signum;

    // A process has ended when uv_spawn() returns.
    return process->ended ? UV_ESRCH : UV_EINVAL;
}

int uv_kill(int pid, int signum)
{
    (void)pid;
    (void)signum;

    return UV_ESRCH;
}

// ----- Signals: Ctrl-C, as SIGINT

static volatile unsigned interrupts;
static int               break_installed;

static int on_break(void)
{
    interrupts++;

    return 1;
}

void uv__dos64_interrupt(void) { interrupts++; }

int uv_signal_init(uv_loop_t *loop, uv_signal_t *handle)
{
    uv__handle_init(loop, (uv_handle_t *)handle, UV_SIGNAL);
    uv__queue_init(&handle->queue);
    handle->signum             = 0;
    handle->signal_cb          = NULL;
    handle->caught_signals     = 0;
    handle->dispatched_signals = 0;

    return 0;
}

static int signal_start(uv_signal_t *handle, uv_signal_cb cb, int signum)
{
    if(signum <= 0) return UV_EINVAL;

    if(!break_installed)
    {
        dos64_set_handler(DOS64_HANDLER_CTRL_C, (void *)on_break);
        break_installed = 1;
    }

    handle->signum             = signum;
    handle->signal_cb          = cb;
    handle->caught_signals     = interrupts;
    handle->dispatched_signals = interrupts;

    if(uv__queue_empty(&handle->queue)) uv__queue_insert_tail(&handle->loop->signal_handles, &handle->queue);

    uv__handle_start(handle);

    return 0;
}

int uv_signal_start(uv_signal_t *handle, uv_signal_cb cb, int signum) { return signal_start(handle, cb, signum); }

int uv_signal_start_oneshot(uv_signal_t *handle, uv_signal_cb cb, int signum)
{ return signal_start(handle, cb, signum); }

int uv_signal_stop(uv_signal_t *handle)
{
    if(!uv__queue_empty(&handle->queue))
    {
        uv__queue_remove(&handle->queue);
        uv__queue_init(&handle->queue);
    }

    uv__handle_stop(handle);

    return 0;
}

void uv__signal_close(uv_signal_t *handle) { uv_signal_stop(handle); }

int uv__dos64_run_signals(uv_loop_t *loop)
{
    struct uv__queue queue;
    int              ran = 0;

    // A callback may stop or close its handle, or others.
    uv__queue_move(&loop->signal_handles, &queue);

    while(!uv__queue_empty(&queue))
    {
        struct uv__queue *q      = uv__queue_head(&queue);
        uv_signal_t      *handle = uv__queue_data(q, uv_signal_t, queue);

        uv__queue_remove(q);
        uv__queue_insert_tail(&loop->signal_handles, q);

        if(handle->signum != SIGINT || handle->dispatched_signals == interrupts) continue;

        handle->dispatched_signals = interrupts;

        if(handle->signal_cb)
        {
            handle->signal_cb(handle, SIGINT);
            ran++;
        }
    }

    return ran;
}