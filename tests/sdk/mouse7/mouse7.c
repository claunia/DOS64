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
 * @file mouse7.c
 * @brief MOUSE7.EXE: the mouse's later calls (D272).
 *
 *     MOUSE7 [seconds]
 *
 * Shows the cursor's visibility and hot spot, the ranges, the sensitivity and the acceleration profiles, chooses the
 * Fast one, then for the seconds given (10 without) counts the calls of an event handler for movement and of an
 * alternate handler for movement with Shift held, saying each second how many each had. Then it sets the PS/2 report
 * rate to 200 a second and says what each call answered.
 */

#include <stdio.h>
#include <stdlib.h>

#include <dos64/dos64.h>

static volatile unsigned main_calls, shift_calls;

static uint64_t on_move(void *context, uint64_t event, uint64_t position, uint64_t mickeys)
{
    (void)context;
    (void)position;
    (void)mickeys;

    if(DOS64_MOUSE_EVENT_CONDITIONS(event) & DOS64_MOUSE_ALT_SHIFT)
        shift_calls++;
    else
        main_calls++;

    return 0;
}

int main(int argc, char *argv[])
{
    int                         seconds = argc > 1 ? atoi(argv[1]) : 10;
    dos64_mouse_cursor          cursor;
    dos64_mouse_ranges          ranges;
    dos64_mouse_alternate       found;
    static dos64_mouse_profiles profiles;

    if(dos64_mouse_reset() <= 0)
    {
        printf("MOUSE7: no mouse\n");
        return 1;
    }

    dos64_mouse_get_cursor(&cursor);
    dos64_mouse_get_ranges(&ranges);
    printf("MOUSE7: cursor %d, hot spot %d,%d; range %d,%d to %d,%d of %d,%d\n", cursor.shown, cursor.hot_x,
           cursor.hot_y, ranges.min_x, ranges.min_y, ranges.max_x, ranges.max_y, ranges.most_x, ranges.most_y);

    dos64_mouse_sensitivity sensitivity;

    dos64_mouse_get_sensitivity(&sensitivity);
    printf("MOUSE7: sensitivity %u across, %u down, %u threshold\n", sensitivity.x, sensitivity.y,
           sensitivity.double_speed);

    int64_t active = dos64_mouse_get_profiles(&profiles);

    for(int i = 0; i < DOS64_MOUSE_PROFILES; i++)
        printf("MOUSE7: profile %d %.16s, %u steps%s\n", i + 1, profiles.names[i], profiles.lengths[i],
               i + 1 == active ? ", in use" : "");

    printf("MOUSE7: profile 3 %lld, profile 9 %lld\n", (long long)dos64_mouse_profile(3),
           (long long)dos64_mouse_profile(9));
    printf("MOUSE7: handler %lld, Shift %lld, no keys %lld\n",
           (long long)dos64_mouse_handler(DOS64_MOUSE_MOVED, on_move, NULL),
           (long long)dos64_mouse_alt_handler(DOS64_MOUSE_MOVED | DOS64_MOUSE_ALT_SHIFT, on_move, NULL),
           (long long)dos64_mouse_alt_handler(DOS64_MOUSE_MOVED, on_move, NULL));
    printf("MOUSE7: Shift's found %lld, mask %02X; Ctrl's found %lld\n",
           (long long)dos64_mouse_get_alt_handler(DOS64_MOUSE_ALT_SHIFT, &found), found.mask,
           (long long)dos64_mouse_get_alt_handler(DOS64_MOUSE_ALT_CTRL, &found));

    for(int s = 0; s < seconds; s++)
    {
        dos64_sleep(1000);
        printf("MOUSE7: %d s: moved %u, with Shift %u\n", s + 1, main_calls, shift_calls);
    }

    printf("MOUSE7: rate 4 %lld, rate 5 %lld\n", (long long)dos64_mouse_rate(4), (long long)dos64_mouse_rate(5));
    dos64_mouse_set_profiles(NULL, 1);
    dos64_mouse_reset();
    return 0;
}