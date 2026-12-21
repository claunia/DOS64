// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file mouse.c
 * @brief The mouse, as INT 33h gave it: its position, buttons and wheel shown as they change, a handler the system
 * calls on its events, and the area the pointer may go in.
 *
 * MOUSE shows the mouse until a key is pressed.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>

/** What the handler counted, which main() shows: the system calls it as it would a hook, between the program's code. */
static volatile uint64_t moves, clicks;

static uint64_t handler(void *context, uint64_t event, uint64_t position, uint64_t mickeys)
{
    (void)context;
    (void)position;
    (void)mickeys;

    uint32_t conditions = DOS64_MOUSE_EVENT_CONDITIONS(event);

    if(conditions & DOS64_MOUSE_MOVED) moves++;

    if(conditions & (DOS64_MOUSE_LEFT_DOWN | DOS64_MOUSE_RIGHT_DOWN | DOS64_MOUSE_MIDDLE_DOWN)) clicks++;

    return 0;
}

/** Writes @p text at @p row of the screen, in @p colour, without moving the cursor. */
static void put(unsigned row, const char *text, unsigned colour)
{
    char line[81];

    snprintf(line, sizeof(line), "%-80s", text);
    dos64_video_write_string(row, 0, line, 80, colour, 0);
}

int main(void)
{
    // Resetting the mouse gives its buttons, 0 without a mouse.
    int64_t buttons = dos64_mouse_reset();

    if(buttons <= 0)
    {
        printf("There is no mouse.\n");
        return 1;
    }

    dos64_mouse_info info;

    memset(&info, 0, sizeof(info));
    dos64_mouse_get_info(&info);

    // A text screen of its own, the pointer kept out of its first four rows, which show what the mouse does.
    dos64_rect screen = {0, 0, 24, 79};
    char       text[96];

    dos64_video_scroll(&screen, 0, 0x17);
    put(0, "MOUSE: move the mouse, press its buttons and turn its wheel; press a key to end.", 0x1F);
    snprintf(text, sizeof(text), "Driver %x.%02x; mice: %u, with %u buttons and %s wheel; the screen is %d by %d.",
             info.version >> 8, info.version & 0xFF, info.mice, info.buttons, info.wheel ? "a" : "no", info.width,
             info.height);
    put(1, text, 0x1E);
    dos64_mouse_range_y(4 * 8, 24 * 8);
    dos64_mouse_handler(DOS64_MOUSE_MOVED | DOS64_MOUSE_LEFT_DOWN | DOS64_MOUSE_RIGHT_DOWN | DOS64_MOUSE_MIDDLE_DOWN,
                        handler, NULL);
    dos64_mouse_show();

    dos64_mouse_status last  = {-1, -1, 0, 0};
    int32_t            wheel = 0;

    while(!dos64_console_status())
    {
        dos64_mouse_status status;

        dos64_mouse_get_status(&status);
        wheel += status.wheel;

        // The pointer moves in pixels, 8 to a character cell, in text modes as in graphics modes.
        if(status.x != last.x || status.y != last.y || status.buttons != last.buttons || status.wheel)
        {
            snprintf(text, sizeof(text), "At %4d,%4d (column %2d, row %2d). Buttons down:%s%s%s%s. Wheel at %d.",
                     status.x, status.y, status.x / 8, status.y / 8, status.buttons & DOS64_MOUSE_LEFT ? " left" : "",
                     status.buttons & DOS64_MOUSE_RIGHT ? " right" : "",
                     status.buttons & DOS64_MOUSE_MIDDLE ? " middle" : "", status.buttons ? "" : " none", wheel);
            put(2, text, 0x1E);
            last = status;
        }

        char counts[64];

        snprintf(counts, sizeof(counts), "The handler saw %llu moves and %llu clicks.", (unsigned long long)moves,
                 (unsigned long long)clicks);
        put(3, counts, 0x1E);

        // Waiting a frame lets the system do its work, rather than this loop.
        dos64_video_wait_retrace();
    }

    dos64_console_read(0);
    dos64_mouse_hide();
    dos64_mouse_handler(0, NULL, NULL);
    dos64_mouse_reset();
    dos64_video_scroll(&screen, 0, 0x07);
    dos64_video_set_cursor(0, 0, 0);

    return 0;
}