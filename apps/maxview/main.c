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
 * @brief MAXVIEW: DOS64's graphical shell, after DR-DOS 6's ViewMAX (D229).
 *
 * So far it shows its desktop and menu bar, with the mouse pointer, until Esc is pressed.
 */

#include <stdio.h>
#include <string.h>

#include "gfx.h"
#include "input.h"
#include "screen.h"

#define MENU_HEIGHT 18

/** The desktop and the menu bar, as ViewMAX's opening display has them. */
static void draw_desktop(screen *s)
{
    static const char *const titles[] = {"File", "Options", "View", "Help"};
    gfx_surface             *g        = &s->surface;

    gfx_pattern_fill(g, (gfx_rect){0, MENU_HEIGHT, SCREEN_WIDTH, SCREEN_HEIGHT - MENU_HEIGHT}, &gfx_half, GFX_BLACK,
                     GFX_WHITE);
    gfx_fill(g, (gfx_rect){0, 0, SCREEN_WIDTH, MENU_HEIGHT}, GFX_WHITE);
    gfx_hline(g, 0, MENU_HEIGHT - 1, SCREEN_WIDTH, GFX_BLACK);

    int x = 8;

    for(size_t i = 0; i < sizeof(titles) / sizeof(titles[0]); i++)
        x = gfx_text(g, &s->font, x, 1, titles[i], strlen(titles[i]), GFX_BLACK, -1) + 16;

    gfx_text(g, &s->font, SCREEN_WIDTH - 8 - 7 * 8, 1, "MAXVIEW", 7, GFX_BLACK, -1);
}

int main(int argc, char **argv)
{
    screen s;

    for(int i = 1; i < argc; i++)
        if(!strcmp(argv[i], "/?"))
        {
            printf("Starts MAXVIEW, DOS64's graphical shell.\n\nMAXVIEW\n");
            return 0;
        }

    if(!screen_open(&s))
    {
        printf("MAXVIEW needs a VGA 640x480 display.\n");
        return 1;
    }

    draw_desktop(&s);
    screen_present(&s, (gfx_rect){0, 0, SCREEN_WIDTH, SCREEN_HEIGHT});

    for(event e;;)
    {
        input_next(&e, 1000);

        if(e.kind == EVENT_KEY && (e.key & 0xFF) == 0x1B) break;
    }

    screen_close(&s);
    return 0;
}