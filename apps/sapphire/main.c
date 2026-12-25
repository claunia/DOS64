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
 * @file main.c
 * @brief SAPPHIRE: the host of Sapphire, DOS64's library for graphical programs (D343, D402).
 *
 * SAPPHIRE.EXE holds Sapphire's components (drawing, windows and events, controls and resources, from lib/sapphire)
 * and runs the programs, which reach them through Sapphire's bindings and carry none of the components' code.
 * Started alone, it runs MAXVIEW, as GEM.EXE ran its Desktop; started with a program, `SAPPHIRE NAME.APP`, it runs
 * that program.
 *
 * For the first integration test, a minimal test program is statically linked and run as a C11 thread (D084), with
 * the bindings reaching the host over in-process pipes (D253). Later, .APP files are loaded dynamically (D343).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <threads.h>

#include <dos64.h>
#include <dos64/pipe.h>

#include "sap_draw.h"

#include "host.h"
#include "testprog.h"

/* The pipes the bindings look for; defined here, set before the program's thread starts. */
extern dos64_pipe *sap_host_request_pipe;
extern dos64_pipe *sap_host_response_pipe;

static void usage(void)
{
    printf("Starts SAPPHIRE, the host of Sapphire, DOS64's library for graphical programs.\n\n"
           "SAPPHIRE [program.APP]\n\n"
           "Started alone, SAPPHIRE runs MAXVIEW, the Desktop. Started with a program, it runs that program.\n"
           "Sapphire's programs are .APP files and its accessories .ACC files, which COMMAND.COM does not run:\n"
           "they are started from MAXVIEW or with SAPPHIRE NAME.APP.\n");
}

/** The screen: a simple RGBA framebuffer for the integration test. */
#define SCREEN_WIDTH  640
#define SCREEN_HEIGHT 480
#define SCREEN_PITCH  (SCREEN_WIDTH * 4)

static uint8_t screen_pixels[SCREEN_PITCH * SCREEN_HEIGHT];

int main(int argc, char **argv)
{
    for(int i = 1; i < argc; i++)
        if(!strcmp(argv[i], "/?"))
        {
            usage();
            return 0;
        }

    printf("SAPPHIRE: integration test starting\n");

    /* Clear the screen to a dark grey. */
    for(int i = 0; i < SCREEN_WIDTH * SCREEN_HEIGHT; i++)
    {
        screen_pixels[i * 4 + 0] = 0x20;
        screen_pixels[i * 4 + 1] = 0x20;
        screen_pixels[i * 4 + 2] = 0x30;
        screen_pixels[i * 4 + 3] = 0xFF;
    }

    /* Create the pipes between the program's thread and the host's main loop (D253). */
    dos64_pipe *request  = dos64_pipe_open(64 * 1024);
    dos64_pipe *response = dos64_pipe_open(64 * 1024);

    if(!request || !response)
    {
        printf("SAPPHIRE: cannot create pipes\n");
        return 1;
    }

    /* Give the pipes to the bindings. */
    sap_host_request_pipe  = request;
    sap_host_response_pipe = response;

    printf("SAPPHIRE: pipes created, starting program thread\n");

    /* Start the test program as a C11 thread (D084). */
    thrd_t program_thread;

    if(thrd_create(&program_thread, testprog_main, NULL) != thrd_success)
    {
        printf("SAPPHIRE: cannot create program thread\n");
        return 1;
    }

    printf("SAPPHIRE: program thread started, running host message loop\n");

    /* Run the host's message loop until the program ends. */
    host_run_program(request, response, screen_pixels, SCREEN_WIDTH, SCREEN_HEIGHT, SCREEN_PITCH);

    /* Wait for the program's thread to end. */
    int result = 0;
    thrd_join(program_thread, &result);

    printf("SAPPHIRE: program ended with %d\n", result);

    sap_host_request_pipe  = NULL;
    sap_host_response_pipe = NULL;

    dos64_pipe_close_write(request);
    dos64_pipe_close_read(response);

    printf("SAPPHIRE: integration test done\n");

    return result;
}
