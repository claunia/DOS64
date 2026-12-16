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
 * @file mousetst.c
 * @brief MOUSETST: shows the mouse cursor and what the mouse does through the INT 33h syscalls, for the runtime tests.
 *
 * MOUSETST shows the cursor and, on the screen's last row, the position, the buttons, the wheel's steps, the presses
 * and releases of the left button and the calls of an event handler, until a key is pressed; then it hides the cursor
 * and writes the totals. MOUSETST /G does the same in VGA's 640x480 16-colour mode, with the graphics cursor.
 */

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <dos64/dos64.h>

static volatile unsigned calls;       ///< Of the event handler.
static volatile unsigned conditions;  ///< All the conditions it was called for.

static uint64_t on_event(void *context, uint64_t event, uint64_t position, uint64_t mickeys)
{
    (void)context;
    (void)position;
    (void)mickeys;

    calls++;
    conditions |= DOS64_MOUSE_EVENT_CONDITIONS(event);
    return 0;
}

/** Writes @p text on row @p row of the text screen, or of the graphics mode's cells. */
static void show(unsigned row, const char *text) { dos64_video_write_string(row, 0, text, strlen(text), 0x1F, 0); }

int main(int argc, char **argv)
{
    bool             graphics = argc > 1 && (!strcmp(argv[1], "/G") || !strcmp(argv[1], "/g"));
    dos64_mouse_info info;
    dos64_video_mode mode;
    int64_t          buttons = dos64_mouse_reset();

    dos64_mouse_get_info(&info);
    printf("Mouse: %d buttons, kind %u, IRQ %u, wheel %u, %u mice, screen %dx%d\n", (int)buttons, info.type, info.irq,
           info.wheel, info.mice, (int)info.width, (int)info.height);

    if(buttons <= 0) return 1;

    if(graphics && dos64_video_set_mode(DOS64_VIDEO_VGA_640X480, 0) < 0)
    {
        printf("No graphics mode.\n");
        return 1;
    }

    // In graphics, some colour bars for the cursor to go over.
    for(unsigned x = 0; graphics && x < 640; x++)
        for(unsigned y = 100; y < 300; y++) dos64_video_set_pixel(x, y, x / 40, 0);

    dos64_video_get_mode(&mode);

    unsigned row   = (graphics ? 480 / 16 : mode.rows) - 1;
    int      wheel = 0, presses = 0, releases = 0;

    dos64_mouse_handler(0xFF, on_event, NULL);
    dos64_mouse_show();

    while(dos64_console_status() <= 0)
    {
        dos64_mouse_status status;
        dos64_mouse_count  count;
        char               line[81];

        dos64_mouse_get_status(&status);
        wheel += status.wheel;
        dos64_mouse_presses(0, &count);
        presses += count.count;
        dos64_mouse_releases(0, &count);
        releases += count.count;
        snprintf(line, sizeof(line), "X=%4d Y=%4d buttons=%02X wheel=%+4d left %d/%d handler %u/%02X          ",
                 (int)status.x, (int)status.y, (unsigned)status.buttons, wheel, presses, releases, calls, conditions);
        show(row, line);
        dos64_sleep(50);
    }

    dos64_console_read(0);
    dos64_mouse_hide();
    dos64_mouse_handler(0, NULL, NULL);

    if(graphics) dos64_video_set_mode(DOS64_VIDEO_TEXT_80X25, 0);

    printf("Wheel %+d, left presses %d, releases %d, handler calls %u, conditions %02X\n", wheel, presses, releases,
           calls, conditions);
    return 0;
}