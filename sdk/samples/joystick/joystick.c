// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file joystick.c
 * @brief Every joystick and gamepad, USB HID ones and Xbox controllers: what each is, then its axes, hats and buttons
 * drawn as they move, those plugged in or out meanwhile coming and going.
 *
 * JOYSTICK lists them and shows them until a key is pressed; JOYSTICK /L only lists them.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>

/** What an axis is, by DOS64_JOYSTICK_AXIS_*. */
static const char *axis_name(unsigned kind)
{
    static const char *const names[] = {"?",     "X",      "Y",        "Z",        "Rx",      "Ry",
                                        "Rz",    "Slider", "Dial",     "Wheel",    "Rudder",  "Throttle",
                                        "Accel", "Brake",  "Steering", "LTrigger", "RTrigger"};

    return kind < sizeof(names) / sizeof(names[0]) ? names[kind] : "?";
}

/** Writes @p text at @p row of the screen, in @p colour, without moving the cursor. */
static void put(unsigned row, const char *text, unsigned colour)
{
    char line[81];

    snprintf(line, sizeof(line), "%-80s", text);
    dos64_video_write_string(row, 0, line, 80, colour, 0);
}

/** Describes joystick @p index into @p info; returns 0 past the last. */
static int describe(unsigned index, dos64_joystick_info *info)
{
    memset(info, 0, sizeof(*info));
    info->size = sizeof(*info);

    return dos64_joystick_get_info(index, info) >= 0;
}

/** Lists the joysticks; returns how many there are. */
static unsigned list(void)
{
    static const char *const kinds[] = {"?", "USB HID", "Xbox 360", "Xbox One"};
    dos64_joystick_info      info;
    unsigned                 count = 0;

    for(; describe(count, &info); count++)
    {
        printf("Joystick %u: %s, %04X:%04X, %s; %u axes, %u hats, %u buttons\n", count + 1, info.name, info.vendor,
               info.product, info.kind < 4 ? kinds[info.kind] : "?", info.axis_count, info.hat_count,
               info.button_count);
        printf("  Axes:");

        for(unsigned a = 0; a < info.axis_count && a < DOS64_JOYSTICK_AXES; a++) printf(" %s", axis_name(info.axes[a]));

        printf("\n");
    }

    if(!count) printf("There is no joystick or gamepad.\n");

    return count;
}

/** Draws joystick @p index from @p row on: its name, an axis to a row with a bar, then its hats and buttons. */
static unsigned draw(unsigned index, unsigned row)
{
    static const char *const directions[] = {"up",   "up-right",  "right", "down-right",
                                             "down", "down-left", "left",  "up-left"};
    dos64_joystick_info      info;
    dos64_joystick_state     state;
    char                     text[128];

    memset(&state, 0, sizeof(state));
    state.size = sizeof(state);

    if(!describe(index, &info) || dos64_joystick_get_state(index, &state) < 0) return row;

    snprintf(text, sizeof(text), "%u: %s, %u reports", index + 1, info.name, state.reports);
    put(row++, text, 0x1F);

    // An axis goes from -32767 to 32767 calibrated, 0 at its centre: a bar of 41 cells with its middle marked.
    for(unsigned a = 0; a < info.axis_count && a < DOS64_JOYSTICK_AXES && row < 24; a++)
    {
        char bar[42];
        int  at = (state.axes[a] + 32767) * 40 / 65534;

        memset(bar, '-', 41);
        bar[20] = '|';
        bar[at] = '#';
        bar[41] = 0;
        snprintf(text, sizeof(text), "  %-8s %6d [%s] raw %d", axis_name(info.axes[a]), state.axes[a], bar,
                 (int)state.raw[a]);
        put(row++, text, 0x17);
    }

    int length = snprintf(text, sizeof(text), "  Hats:");

    for(unsigned h = 0; h < info.hat_count && h < DOS64_JOYSTICK_HATS; h++)
        length += snprintf(text + length, sizeof(text) - (size_t)length, " %s",
                           state.hats[h] < 8 ? directions[state.hats[h]] : "centred");

    put(row++, info.hat_count ? text : "  No hats", 0x17);

    // A digit for each button, shown while it is down.
    length = snprintf(text, sizeof(text), "  Buttons:");

    for(unsigned b = 0; b < info.button_count && b < DOS64_JOYSTICK_BUTTONS; b++)
        length += snprintf(text + length, sizeof(text) - (size_t)length, " %c",
                           state.buttons & 1u << b ? '0' + (int)((b + 1) % 10) : '.');

    put(row++, text, 0x17);

    return row;
}

int main(int argc, char **argv)
{
    list();

    if(argc > 1 && (argv[1][0] == '/' || argv[1][0] == '-') && (argv[1][1] == 'L' || argv[1][1] == 'l')) return 0;

    printf("Press a key to show them as they move.\n");
    dos64_console_read(0);

    dos64_rect screen = {0, 0, 24, 79};

    dos64_video_scroll(&screen, 0, 0x17);
    put(0, "JOYSTICK: move the sticks and press the buttons; press a key to end.", 0x1E);

    while(!dos64_console_status())
    {
        // Each time round, as many as are plugged in now: one unplugged leaves its number to the next.
        unsigned row = 2, now = 0;

        for(dos64_joystick_info info; describe(now, &info) && row < 20; now++) row = draw(now, row) + 1;

        if(!now) put(row++, "There is no joystick or gamepad: plug one in.", 0x17);

        // The rows below, cleared of what a device that went left there.
        for(; row < 25; row++) put(row, "", 0x17);

        // Waiting a frame lets the system do its work, rather than this loop.
        dos64_video_wait_retrace();
    }

    dos64_console_read(0);
    dos64_video_scroll(&screen, 0, 0x07);
    dos64_video_set_cursor(0, 0, 0);

    return 0;
}