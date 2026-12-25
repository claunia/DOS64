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
 * @brief The mouse, as INT 33h gave it: its position, buttons, wheel and movement shown as they change, a handler the
 * system calls on its events, the area the pointer may go in, its speed, and its cursor in text and graphics modes.
 *
 * MOUSE shows the mouse in the text mode until Esc is pressed. + and - make the pointer faster and slower, C changes
 * the text cursor, and G goes to VGA's 640 by 480 graphics mode, with a cursor of its own, where the left button draws
 * and the right one clears, until a key brings the text screen back.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#define KEY_ESCAPE 0x1B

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

/** The next key typed, without waiting: its character, or its scan code + 256 for keys without one; 0 for none. */
static int key(void)
{
    int64_t word = dos64_keyboard_read();

    if(word < 0) return 0;

    return word & 0xFF ? (int)(word & 0xFF) : (int)(word >> 8 & 0xFF) + 256;
}

/**
 * The text cursors: a software cursor changes the cell under the pointer, keeping of its character and attribute what
 * the screen mask keeps and flipping what the cursor mask has; a hardware one is the text cursor's scan lines.
 */
static const struct
{
    unsigned    type, first, second;
    const char *name;
} text_cursors[] = {
    {DOS64_MOUSE_SOFTWARE, 0x77FF, 0x7700,    "software, the cell's colours inverted"},
    {DOS64_MOUSE_SOFTWARE, 0x0000, 0x4E1E, "software, a yellow triangle on red (1Eh)"},
    {DOS64_MOUSE_HARDWARE,      0,     15,             "hardware, scan lines 0 to 15"},
};

/**
 * The graphics cursor: 16 rows of the screen mask, ANDed with the screen, then 16 of the cursor mask, XORed with it,
 * each row's leftmost pixel in bit 15. This one is a white cross outlined in black, with a hole in the middle where its
 * hot spot is.
 */
static const uint16_t cross[32] = {
    // The screen mask: 0 where the cross and its outline are, which the cursor mask then makes white or leaves black.
    0xFC7F, 0xFC7F, 0xFC7F, 0xFC7F, 0xFC7F, 0xFC7F, 0x0381, 0x0381, 0x0381, 0xFC7F, 0xFC7F, 0xFC7F, 0xFC7F, 0xFC7F,
    0xFC7F, 0xFFFF,
    // The cursor mask: the cross's white pixels.
    0x0000, 0x0100, 0x0100, 0x0100, 0x0100, 0x0100, 0x0000, 0x7C7C, 0x0000, 0x0100, 0x0100, 0x0100, 0x0100, 0x0100,
    0x0000, 0x0000};

/** The graphics mode: VGA's 640 by 480 in 16 colours, where the left button draws and the right one clears. */
static void graphics(void)
{
    dos64_video_mode mode;

    if(dos64_video_set_mode(DOS64_VIDEO_VGA_640X480, 0) < 0 || dos64_video_get_mode(&mode) < 0)
    {
        put(24, "There is no 640 by 480 graphics mode.", 0x4F);
        return;
    }

    // The pointer goes over the whole screen but the first row of text, in pixels, drawn with its new shape, its hot
    // spot at 7,7.
    dos64_mouse_range_x(0, mode.width - 1);
    dos64_mouse_range_y(16, mode.height - 1);
    dos64_mouse_graphics_cursor(7, 7, cross);
    dos64_mouse_set_position(mode.width / 2, mode.height / 2);

    const char title[] = "Left button: draw. Right button: clear. A key: back to text.";

    dos64_video_write_string(0, 0, title, sizeof(title) - 1, 15, 0);
    dos64_mouse_show();

    int last_x = -1, last_y = -1;

    while(!key())
    {
        dos64_mouse_status status;

        dos64_mouse_get_status(&status);

        // DOS64 draws the cursor over the screen without changing it, so a program draws under it without hiding it
        // first, as programs had to with INT 33h. The pointer may have gone far since the last frame: a line joins
        // where it was to where it is.
        if(status.buttons & DOS64_MOUSE_LEFT)
        {
            if(last_x < 0)
            {
                last_x = status.x;
                last_y = status.y;
            }

            int steps =
                abs(status.x - last_x) > abs(status.y - last_y) ? abs(status.x - last_x) : abs(status.y - last_y);

            for(int i = 0; i <= steps; i++)
            {
                int x = last_x + (steps ? (status.x - last_x) * i / steps : 0);
                int y = last_y + (steps ? (status.y - last_y) * i / steps : 0);

                dos64_video_set_pixel((unsigned)x, (unsigned)y, 14, 0);
            }

            last_x = status.x;
            last_y = status.y;
        }
        else
            last_x = -1;

        if(status.buttons & DOS64_MOUSE_RIGHT)
        {
            dos64_rect area = {16, 0, (uint16_t)(mode.height - 1), (uint16_t)(mode.width - 1)};

            dos64_video_scroll(&area, 0, 0);
        }

        dos64_video_wait_retrace();
    }

    dos64_mouse_hide();
}

/** The text screen, with its rows of what the mouse does, the pointer kept below them. */
static void text_screen(const dos64_mouse_info *info)
{
    dos64_rect screen = {0, 0, 24, 79};
    char       text[96];

    dos64_video_scroll(&screen, 0, 0x17);
    put(0, "MOUSE: move it, press its buttons, turn its wheel. +/- speed, C cursor, G graphics, Esc ends.", 0x1F);
    snprintf(text, sizeof(text), "Driver %x.%02x; mice: %u, with %u buttons and %s wheel; the screen is %d by %d.",
             info->version >> 8, info->version & 0xFF, info->mice, info->buttons, info->wheel ? "a" : "no", info->width,
             info->height);
    put(1, text, 0x1E);
    dos64_mouse_range_x(0, 79 * 8);
    dos64_mouse_range_y(6 * 8, 24 * 8);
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

    dos64_mouse_info        info;
    dos64_mouse_sensitivity speed;
    dos64_video_mode        mode;

    memset(&info, 0, sizeof(info));
    dos64_mouse_get_info(&info);
    dos64_mouse_get_sensitivity(&speed);
    dos64_video_get_mode(&mode);

    text_screen(&info);
    dos64_mouse_handler(DOS64_MOUSE_MOVED | DOS64_MOUSE_LEFT_DOWN | DOS64_MOUSE_RIGHT_DOWN | DOS64_MOUSE_MIDDLE_DOWN,
                        handler, NULL);
    dos64_mouse_show();

    dos64_mouse_status last      = {-1, -1, 0, 0};
    int32_t            wheel     = 0;
    int64_t            mickeys_x = 0, mickeys_y = 0;
    unsigned           sensitivity = speed.x, cursor = 0;
    char               text[96];
    int                c;

    while((c = key()) != KEY_ESCAPE)
    {
        // The speed: 1 to 100, 50 the normal one, across and down; the double speed threshold's is kept.
        if((c == '+' && sensitivity < 100) || (c == '-' && sensitivity > 10))
        {
            sensitivity = c == '+' ? sensitivity + 10 : sensitivity - 10;
            dos64_mouse_set_sensitivity(sensitivity, sensitivity, speed.double_speed);
        }
        else if(c == 'c' || c == 'C')
        {
            cursor = (cursor + 1) % (sizeof(text_cursors) / sizeof(text_cursors[0]));
            dos64_mouse_text_cursor(text_cursors[cursor].type, text_cursors[cursor].first, text_cursors[cursor].second);
        }
        else if(c == 'g' || c == 'G')
        {
            dos64_mouse_hide();
            graphics();

            // Back in the text mode, where the mouse keeps the text cursor it had.
            dos64_video_set_mode(mode.number, 0);
            text_screen(&info);
            last.x = -1;
            dos64_mouse_show();
        }

        dos64_mouse_status status;
        int32_t            dx = 0, dy = 0;

        dos64_mouse_get_status(&status);
        wheel += status.wheel;

        // The mickeys: how far the mouse itself moved, in its own steps, wherever the pointer could go.
        dos64_mouse_mickeys(&dx, &dy);
        mickeys_x += dx;
        mickeys_y += dy;

        // The pointer moves in pixels, 8 to a character cell, in text modes as in graphics modes.
        if(status.x != last.x || status.y != last.y || status.buttons != last.buttons || status.wheel || dx || dy)
        {
            snprintf(text, sizeof(text), "At %4d,%4d (column %2d, row %2d). Buttons down:%s%s%s%s. Wheel at %d.",
                     status.x, status.y, status.x / 8, status.y / 8, status.buttons & DOS64_MOUSE_LEFT ? " left" : "",
                     status.buttons & DOS64_MOUSE_RIGHT ? " right" : "",
                     status.buttons & DOS64_MOUSE_MIDDLE ? " middle" : "", status.buttons ? "" : " none", wheel);
            put(2, text, 0x1E);
            snprintf(text, sizeof(text), "The mouse moved %lld mickeys across and %lld down.", (long long)mickeys_x,
                     (long long)mickeys_y);
            put(3, text, 0x1E);
            last = status;
        }

        snprintf(text, sizeof(text), "The handler saw %llu moves and %llu clicks.", (unsigned long long)moves,
                 (unsigned long long)clicks);
        put(4, text, 0x1E);
        snprintf(text, sizeof(text), "Speed %u of 100. Text cursor: %s.", sensitivity, text_cursors[cursor].name);
        put(5, text, 0x1E);

        // Waiting a frame lets the system do its work, rather than this loop.
        dos64_video_wait_retrace();
    }

    // Everything put back: the handler gone, the speed and the cursor as they were, and the screen cleared.
    dos64_mouse_hide();
    dos64_mouse_handler(0, NULL, NULL);
    dos64_mouse_set_sensitivity(speed.x, speed.y, speed.double_speed);
    dos64_mouse_reset();

    dos64_rect screen = {0, 0, 24, 79};

    dos64_video_scroll(&screen, 0, 0x07);
    dos64_video_set_cursor(0, 0, 0);

    return 0;
}