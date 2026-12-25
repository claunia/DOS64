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
 * @file app.c
 * @brief SAPPHIRE's .APP loading lifecycle (D403): map the image with DOS64_SYS_LOAD_MODULE, create the pipe pair
 * (D253), set the globals the bindings look for, start a C11 thread (D084) at the entry point, run the host's
 * message loop until the program ends, join the thread, and unload with DOS64_SYS_UNLOAD_MODULE.
 *
 * The .APP is mapped into this process's address space, so its bindings and this host's components share one
 * address space; they never link into one binary, since both define the same public symbols (D402). The pipes are
 * the rendezvous: the host sets sap_host_request_pipe and sap_host_response_pipe before the thread starts, and the
 * .APP's sap_init() finds them there.
 */

#include <stdlib.h>
#include <threads.h>

#include <dos64.h>
#include <dos64/pipe.h>

#include "sap_draw.h"

#include "app.h"
#include "host.h"

/** The host's pipes, which the bindings look for; defined in host.c. */
extern dos64_pipe *sap_host_request_pipe;
extern dos64_pipe *sap_host_response_pipe;

/** A .APP's entry point: no arguments, returns the exit code. */
typedef int (*app_entry_fn)(void);

/** The argument the trampoline passes to the .APP's entry point. */
typedef struct
{
    app_entry_fn entry;
    int          result;
} app_thread_arg;

/** Adapts the C11 thread signature to the .APP's entry point. */
static int app_trampoline(void *arg)
{
    app_thread_arg *a = (app_thread_arg *)arg;

    a->result = a->entry();

    return 0;
}

int app_run(const char *path, void *screen_pixels, int width, int height, int pitch, sap_pixel_format format)
{
    void *entry = NULL;
    void *base  = dos64_load_module(path, &entry);

    if(DOS64_FAILED(base) || !entry) return (int)(intptr_t)base;

    dos64_pipe *request  = dos64_pipe_open(0);
    dos64_pipe *response = dos64_pipe_open(0);

    if(!request || !response)
    {
        if(request) dos64_pipe_close_write(request);
        if(response) dos64_pipe_close_write(response);
        dos64_unload_module(base);
        return -1;
    }

    /* Give the bindings the pipes before the thread starts; sap_init() finds them. */
    sap_host_request_pipe  = request;
    sap_host_response_pipe = response;

    app_thread_arg arg = {(app_entry_fn)entry, 0};
    thrd_t         thread;

    if(thrd_create(&thread, app_trampoline, &arg) != thrd_success)
    {
        sap_host_request_pipe  = NULL;
        sap_host_response_pipe = NULL;
        dos64_pipe_close_write(request);
        dos64_pipe_close_read(request);
        dos64_pipe_close_write(response);
        dos64_pipe_close_read(response);
        dos64_unload_module(base);
        return -1;
    }

    /* The host's message loop, in this thread, until the program ends. */
    host_run_program(request, response, screen_pixels, width, height, pitch, format);

    int result = 0;
    thrd_join(thread, &result);

    /* The program ended: drop the pipes and unload the image. */
    sap_host_request_pipe  = NULL;
    sap_host_response_pipe = NULL;

    dos64_pipe_close_write(request);
    dos64_pipe_close_read(request);
    dos64_pipe_close_write(response);
    dos64_pipe_close_read(response);

    dos64_unload_module(base);

    return arg.result;
}
