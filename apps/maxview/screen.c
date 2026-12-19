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
 * @file screen.c
 * @brief MAXVIEW's screen: VGA's 640x480 16-colour mode mapped into the program, its fonts and the mouse pointer.
 *
 * The kernel scales the mode onto the display and draws the mouse pointer over it without changing the pixels, so
 * drawing never has to hide it (D229).
 */

#include <dos64/dos64.h>

#include "schemes.h"
#include "screen.h"

static dos64_video_state saved;
static uint8_t           font16[256 * 16], font8[256 * 8];

bool screen_open(screen *s)
{
    dos64_video_map map;

    dos64_video_save_restore(&saved, 1);

    if(dos64_video_set_mode(DOS64_VIDEO_VGA_640X480, 0) < 0 || dos64_video_map_screen(&map) < 0 ||
       map.bits_per_pixel > 8 || map.width < SCREEN_WIDTH || map.height < SCREEN_HEIGHT)
    {
        dos64_video_save_restore(&saved, 0);
        return false;
    }

    gfx_init(&s->surface, map.address, (int)map.pitch, SCREEN_WIDTH, SCREEN_HEIGHT);

    // GEM's palette, which ViewMAX's colours are: each colour's palette register says which DAC entry it takes.
    uint8_t   registers[17], rgb[16][3];
    dos64_rgb dac;

    schemes_palette(rgb);
    dos64_video_get_palette(registers);

    for(int i = 0; i < 16; i++)
    {
        dac = (dos64_rgb){rgb[i][0], rgb[i][1], rgb[i][2]};
        dos64_video_set_dac(registers[i], 1, &dac);
    }

    dos64_video_get_font(16, font16);
    dos64_video_get_font(8, font8);
    s->font  = (gfx_font){16, font16};
    s->small = (gfx_font){8, font8};

    s->mouse = dos64_mouse_reset() > 0;

    if(s->mouse)
    {
        dos64_mouse_range_x(0, SCREEN_WIDTH - 1);
        dos64_mouse_range_y(0, SCREEN_HEIGHT - 1);
        dos64_mouse_show();
    }

    return true;
}

void screen_present(screen *s, gfx_rect r)
{
    (void)s;

    if(r.w <= 0 || r.h <= 0) return;

    dos64_rect area = {(uint16_t)r.y, (uint16_t)r.x, (uint16_t)(r.y + r.h - 1), (uint16_t)(r.x + r.w - 1)};

    dos64_video_present(&area);
}

void screen_close(screen *s)
{
    if(s->mouse) dos64_mouse_hide();

    dos64_video_save_restore(&saved, 0);
}