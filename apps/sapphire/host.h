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
 * @file host.h
 * @brief SAPPHIRE's host message loop: carries out a program's requests with the components of lib/sapphire.
 */

#ifndef SAPPHIRE_HOST_HOST_H
#define SAPPHIRE_HOST_HOST_H

#include <dos64/pipe.h>

#include "sap_draw.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** The pipes the bindings look for; set by app.c before a program's thread starts, cleared when it ends. */
    extern dos64_pipe *sap_host_request_pipe;
    extern dos64_pipe *sap_host_response_pipe;

    /** Runs the host's message loop for one program: reads requests from @p request, carries them out with the
     *  components, and writes answers to @p response, until the program ends. @p screen_pixels is the display's
     *  framebuffer, @p width by @p height pixels, @p pitch bytes a row, in the format @p format. */
    int host_run_program(dos64_pipe *request, dos64_pipe *response, void *screen_pixels, int width, int height,
                         int pitch, sap_pixel_format format);

#ifdef __cplusplus
}
#endif

#endif  // SAPPHIRE_HOST_HOST_H
