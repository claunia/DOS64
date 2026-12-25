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
 * @file host.c
 * @brief SAPPHIRE's host message loop: reads requests from a program's bindings and carries them out with the
 * components of lib/sapphire (D343, D402).
 *
 * The host sets up a pair of dos64_pipe's (D253) before starting a program's coroutine, and gives them to the
 * bindings through sap_host_request_pipe and sap_host_response_pipe. The loop reads a request header and payload,
 * dispatches to the components, and writes an answer header and payload.
 *
 * The screen surface and the bitmaps and windows the program creates are the host's; the program only ever sees
 * opaque handles.
 */

#include <stdlib.h>
#include <string.h>

#include <dos64/pipe.h>

#include <sapphire/draw.h>
#include <sapphire/window.h>

#include "../../sdk/sapphire/sap_protocol.h"

#include "host.h"

/** The pipes the bindings look for; set before a program's coroutine starts, cleared when it ends. */
dos64_pipe *sap_host_request_pipe  = NULL;
dos64_pipe *sap_host_response_pipe = NULL;

/** The host's state for one program: its pipes, its screen surface, its bitmaps and windows. */
typedef struct host_program
{
    dos64_pipe *request;
    dos64_pipe *response;
    sap_surface screen;
    void       *screen_pixels;
    int         screen_width, screen_height, screen_pitch;
    /* TODO(D402): bitmap and window handle tables. */
} host_program;

/** Converts a protocol colour to a component colour. */
static sap_colour to_colour(sap_msg_colour c)
{
    return (sap_colour){c.r, c.g, c.b, c.a};
}

/** Converts a protocol rect to a component rect. */
static sap_rect to_rect(sap_msg_rect r)
{
    return (sap_rect){r.x, r.y, r.w, r.h};
}

/** Writes an answer header and payload. */
static void answer(host_program *p, int64_t result, const void *payload, uint32_t payload_size)
{
    sap_msg_answer_header ans = {result, payload_size};

    dos64_pipe_write(p->response, &ans, sizeof(ans));

    if(payload_size) dos64_pipe_write(p->response, payload, payload_size);
}

/** Reads a payload of @p size bytes into @p buffer. Returns false when the pipe ends. */
static bool read_payload(host_program *p, void *buffer, uint32_t size)
{
    return dos64_pipe_read_all(p->request, buffer, size) == (int64_t)size;
}

/** Carries out one request. Returns false when the program ended (SAP_MSG_EXIT or the pipe closed). */
static bool dispatch(host_program *p)
{
    sap_msg_request_header req;

    if(dos64_pipe_read_all(p->request, &req, sizeof(req)) != (int64_t)sizeof(req)) return false;

    switch(req.function)
    {
        case SAP_MSG_INIT:
            answer(p, 0, NULL, 0);
            return true;

        case SAP_MSG_EXIT:
            answer(p, 0, NULL, 0);
            return false;

        case SAP_MSG_DRAW_PIXEL:
        {
            sap_msg_draw_line_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            sap_draw_pixel(&p->screen, pl.x, pl.y, to_colour(pl.colour));
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_FILL:
        {
            sap_msg_draw_rect_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            sap_draw_fill(&p->screen, to_rect(pl.rect), to_colour(pl.colour));
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_HLINE:
        {
            sap_msg_draw_line_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            sap_draw_hline(&p->screen, pl.x, pl.y, pl.length, to_colour(pl.colour));
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_VLINE:
        {
            sap_msg_draw_line_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            sap_draw_vline(&p->screen, pl.x, pl.y, pl.length, to_colour(pl.colour));
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_FRAME:
        {
            sap_msg_draw_rect_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            sap_draw_frame(&p->screen, to_rect(pl.rect), pl.thickness, to_colour(pl.colour));
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_LINE:
        {
            sap_msg_draw_line_to_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            sap_draw_line(&p->screen, pl.x0, pl.y0, pl.x1, pl.y1, to_colour(pl.colour));
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_CLIP:
        {
            sap_msg_draw_rect_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            sap_surface_clip(&p->screen, to_rect(pl.rect));
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_UNCLIP:
            sap_surface_unclip(&p->screen);
            answer(p, 0, NULL, 0);
            return true;

        case SAP_MSG_DRAW_INVERT:
        {
            sap_msg_draw_rect_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            sap_draw_invert(&p->screen, to_rect(pl.rect));
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_FLUSH:
        {
            sap_msg_draw_flush_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            /* TODO(D402): present the rectangle to the display. */
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_BITMAP_NEW:
        {
            sap_msg_bitmap_new_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            /* TODO(D402): allocate a bitmap and return its handle. */
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_BITMAP_FREE:
        {
            uint32_t handle;

            if(!read_payload(p, &handle, sizeof(handle))) return false;

            /* TODO(D402): free the bitmap. */
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_SCREEN:
        {
            /* TODO(D402): return the screen's dimensions and format. */
            answer(p, 0, NULL, 0);
            return true;
        }

        default:
            /* Drain the payload and answer an error. */
            if(req.payload_size)
            {
                uint8_t dump[256];
                uint32_t left = req.payload_size;

                while(left)
                {
                    uint32_t n = left < sizeof(dump) ? left : sizeof(dump);
                    if(!read_payload(p, dump, n)) return false;
                    left -= n;
                }
            }

            answer(p, -1, NULL, 0);
            return true;
    }
}

int host_run_program(dos64_pipe *request, dos64_pipe *response, void *screen_pixels, int width, int height,
                     int pitch)
{
    host_program p = {0};

    p.request        = request;
    p.response       = response;
    p.screen_pixels  = screen_pixels;
    p.screen_width   = width;
    p.screen_height  = height;
    p.screen_pitch   = pitch;

    sap_surface_init(&p.screen, screen_pixels, pitch, width, height, SAP_PIXEL_RGBA);

    /* Give the bindings the pipes. */
    sap_host_request_pipe  = request;
    sap_host_response_pipe = response;

    /* TODO(D402): start the program's coroutine here; it calls sap_init() and runs. */

    /* The message loop: carry out requests until the program ends. */
    while(dispatch(&p))
        ;

    sap_host_request_pipe  = NULL;
    sap_host_response_pipe = NULL;

    return 0;
}
