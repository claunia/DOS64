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
 * @file app_entry.c
 * @brief MAXVIEW's .APP entry point: app_main(), sap_init(), the desktop loop, sap_exit() (D343, D403).
 *
 * A .APP is its own format (D343, D403), neither an executable nor a DLL: SAPPHIRE.EXE maps this image into its
 * address space with DOS64_SYS_LOAD_MODULE and starts a C11 thread at dos64_sap_start from sapcrt1.cpp, passing
 * the pipe pair as arguments. app_main stores them in the globals the bindings look for, and sap_init() finds
 * them there; sap_exit() disconnects, which ends the host's message loop.
 */

#include <dos64/pipe.h>

#include <sapphire/sapphire.h>

/** The host's pipes, which the bindings look for; set from app_main's arguments before sap_init(). */
dos64_pipe *sap_host_request_pipe  = NULL;
dos64_pipe *sap_host_response_pipe = NULL;

/** MAXVIEW's main loop, in main.c: everything but the screen setup and the host connection. */
int maxview_main(sap_handle *h);

/** The .APP's entry point, which sapcrt1.cpp's dos64_sap_start calls. The host passes the request pipe as the
 *  first argument and the response pipe as the second. */
int app_main(dos64_pipe *request, dos64_pipe *response)
{
    sap_host_request_pipe  = request;
    sap_host_response_pipe = response;

    sap_handle *h = sap_init();

    if(!h) return 1;

    int result = maxview_main(h);

    sap_exit(h);

    return result;
}
