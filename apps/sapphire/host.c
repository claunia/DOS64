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

#include <dos64.h>
#include <dos64/pipe.h>

#include "sap_draw.h"
#include "sap_window.h"
#include "sap_control.h"

#include "../../sdk/sapphire/sap_protocol.h"

#include "host.h"
#include "input.h"

/** The pipes the bindings look for; set by app.c before a program's thread starts, cleared when it ends. */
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
    sap_theme   theme;
    sap_bitmap_font font;
    uint8_t     font_data[256 * 16];
    sap_event_queue *events;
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

/* ----- Menu support: deserialize the menubar, poll hardware, present. */

/** The host's present callback: shows a rectangle of the screen. */
static host_program *present_program;
static void host_present(sap_rect r)
{
    if(r.w <= 0 || r.h <= 0 || !present_program) return;
    dos64_rect area = {(uint16_t)r.y, (uint16_t)r.x, (uint16_t)(r.y + r.h - 1), (uint16_t)(r.x + r.w - 1)};
    dos64_video_present(&area);
}

/** The poll callback for the menu loop: feeds the event queue from the hardware. */
static void host_poll(sap_event_queue *q, void *ctx)
{
    (void)ctx;
    host_input_poll(q, 100);
}

/** Deserializes a menubar from the protocol into @p bar, allocating its strings and items.
 *  Reads from the request pipe. Returns false on error. */
static bool read_menubar(host_program *p, sap_menubar *bar, int32_t count, int32_t right)
{
    bar->menus = calloc((size_t)count, sizeof(sap_menu));
    if(!bar->menus) return false;
    bar->count = count;
    bar->right = right;

    for(int32_t i = 0; i < count; i++)
    {
        uint32_t title_len;
        if(!read_payload(p, &title_len, sizeof(uint32_t))) return false;

        char *title = malloc(title_len + 1);
        if(!title) return false;
        if(!read_payload(p, title, title_len)) { free(title); return false; }
        title[title_len] = 0;
        bar->menus[i].title = title;

        int32_t item_count;
        if(!read_payload(p, &item_count, sizeof(int32_t))) return false;

        bar->menus[i].items = calloc((size_t)item_count, sizeof(sap_menu_item));
        if(!bar->menus[i].items) return false;
        bar->menus[i].count = item_count;

        for(int32_t j = 0; j < item_count; j++)
        {
            uint8_t  flags;
            int32_t  command;
            uint32_t label_len;

            if(!read_payload(p, &flags, sizeof(uint8_t))) return false;
            if(!read_payload(p, &command, sizeof(int32_t))) return false;
            if(!read_payload(p, &label_len, sizeof(uint32_t))) return false;

            bar->menus[i].items[j].enabled = (flags & 0x01) != 0;
            bar->menus[i].items[j].checked = (flags & 0x02) != 0;
            bar->menus[i].items[j].command = command;

            if(flags & 0x80 || label_len == 0)
            {
                bar->menus[i].items[j].label = NULL;
            }
            else
            {
                char *label = malloc(label_len + 1);
                if(!label) return false;
                if(!read_payload(p, label, label_len)) { free(label); return false; }
                label[label_len] = 0;
                bar->menus[i].items[j].label = label;
            }
        }
    }

    return true;
}

/** Frees a menubar read_menubar() made. */
static void free_menubar(sap_menubar *bar)
{
    if(!bar->menus) return;

    for(int i = 0; i < bar->count; i++)
    {
        free((void *)bar->menus[i].title);

        for(int j = 0; j < bar->menus[i].count; j++)
            free((void *)bar->menus[i].items[j].label);

        free(bar->menus[i].items);
    }

    free(bar->menus);
    bar->menus = NULL;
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

        case SAP_MSG_DRAW_GET_PIXEL:
        {
            sap_msg_draw_get_pixel_payload pl;
            sap_msg_colour                 ans;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            /* TODO(D402): read the pixel from the screen surface. For now, return black. */
            ans = (sap_msg_colour){0, 0, 0, 0xFF};
            answer(p, 0, &ans, sizeof(ans));
            return true;
        }

        case SAP_MSG_DRAW_PATTERN_FILL:
        {
            sap_msg_draw_pattern_payload pl;
            sap_pattern                  pattern;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            memcpy(pattern.rows, pl.pattern, 8);
            sap_draw_pattern_fill(&p->screen, to_rect(pl.rect), &pattern, to_colour(pl.foreground),
                                  to_colour(pl.background));
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_PATTERN_FILL_OVER:
        {
            sap_msg_draw_pattern_payload pl;
            sap_pattern                  pattern;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            memcpy(pattern.rows, pl.pattern, 8);
            sap_draw_pattern_fill_over(&p->screen, to_rect(pl.rect), &pattern, to_colour(pl.foreground));
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_DOTTED_HLINE:
        {
            sap_msg_draw_dotted_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            sap_draw_dotted_hline(&p->screen, pl.x, pl.y, pl.w, to_colour(pl.colour));
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_SAVE:
        {
            sap_msg_draw_save_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            /* TODO(D402): allocate a save buffer, copy the pixels, return a handle. */
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_RESTORE:
        {
            sap_msg_draw_restore_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            /* TODO(D402): restore the saved pixels. */
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_SAVE_FREE:
        {
            sap_msg_draw_restore_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            /* TODO(D402): free the save buffer. */
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_SAVE_SIZE:
        {
            sap_msg_draw_save_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            /* TODO(D402): return the bytes a save needs. */
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_BITMAP_DRAW:
        {
            sap_msg_draw_bitmap_draw_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            /* TODO(D402): look up the bitmap by handle and draw it. */
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_FONT_UPLOAD:
        {
            sap_msg_font_upload_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            /* Drain the glyph data. */
            uint8_t dump[256];
            uint32_t left = pl.glyphs_bytes;

            while(left)
            {
                uint32_t n = left < sizeof(dump) ? left : sizeof(dump);
                if(!read_payload(p, dump, n)) return false;
                left -= n;
            }

            /* TODO(D402): store the font, return a handle. */
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_FONT_FREE:
        {
            sap_msg_font_free_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            /* TODO(D402): free the font. */
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_BITMAP_UPLOAD:
        {
            sap_msg_bitmap_upload_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            /* Drain the mask and image data. */
            uint8_t dump[256];
            uint32_t left = pl.mask_bytes + pl.image_bytes;

            while(left)
            {
                uint32_t n = left < sizeof(dump) ? left : sizeof(dump);
                if(!read_payload(p, dump, n)) return false;
                left -= n;
            }

            /* TODO(D402): store the bitmap, return a handle. */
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

        case SAP_MSG_MENU_RUN:
        {
            sap_msg_menu_run_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            sap_menubar bar = {0};

            if(!read_menubar(p, &bar, pl.count, pl.right))
            {
                free_menubar(&bar);
                answer(p, -1, NULL, 0);
                return true;
            }

            present_program = p;

            int command = sap_menu_run_host(&p->screen, &p->font, &p->theme, &bar, pl.width, pl.height,
                                            pl.menu_index, pl.by_mouse != 0, pl.click_menus != 0,
                                            p->events, host_poll, NULL, host_present);

            present_program = NULL;
            free_menubar(&bar);

            answer(p, command, NULL, 0);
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
                     int pitch, sap_pixel_format format)
{
    host_program p = {0};

    p.request        = request;
    p.response       = response;
    p.screen_pixels  = screen_pixels;
    p.screen_width   = width;
    p.screen_height  = height;
    p.screen_pitch   = pitch;

    sap_surface_init(&p.screen, screen_pixels, pitch, width, height, format);

    /* The host's theme and font, for the menus and dialogs it draws itself. */
    p.theme = sap_theme_default();
    dos64_video_get_font(16, p.font_data);
    p.font = (sap_bitmap_font){16, p.font_data};

    /* The host's own event queue, for the menu and dialog loops. */
    p.events = sap_event_queue_new();

    /* The message loop: carry out requests until the program ends. */
    while(dispatch(&p))
        ;

    if(p.events) sap_event_queue_free(p.events);

    return 0;
}
