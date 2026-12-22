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
 * @file mouse_state.h
 * @brief A mouse driver's state as INT 33h programs see it: position, buttons, counts, ranges, speed and cursor.
 *
 * The position is in virtual screen coordinates, as on Microsoft's mouse driver: the pixels of a graphics mode, 640
 * across for the modes 320 pixels wide, and eight a character cell in text modes, sixteen across in 40-column ones.
 * Positions are rounded down to the mode's step, a whole cell in text modes. Movement comes in mickeys, the mouse's
 * own counts, which the mickey ratio turns into pixels (8 mickeys for 8 pixels across, 16 for 8 down, by default),
 * after the sensitivity scales them and when they come faster than the double speed threshold, doubles them.
 *
 * An acceleration profile, one of four as MS Mouse 7's (INT 33h AX=002Bh to 002Dh), speeds the pointer up further as
 * the mouse moves faster: up to 32 steps of a speed, in mickeys a thirtieth of a second, and the factor, in sixteenths,
 * of the speeds from it on. DOS64's first profile, the one chosen at first, adds nothing (D272).
 *
 * Each change reports which of INT 33h AX=000Ch's conditions it raised, with the wheel as CuteMouse's bit 7, so that
 * whoever keeps the state can call a program's event handler. The library keeps no time and knows no hardware: the
 * caller passes how long ago the last movement was, and draws the cursor where the state says.
 */

#ifndef DOS64_MOUSE_MOUSE_H
#define DOS64_MOUSE_MOUSE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define MOUSE_BUTTONS 5  ///< Left, right, middle, and the fourth and fifth buttons of five-button mice.

#define MOUSE_LEFT    0x01
#define MOUSE_RIGHT   0x02
#define MOUSE_MIDDLE  0x04
#define MOUSE_BUTTON4 0x08
#define MOUSE_BUTTON5 0x10

/// The conditions of an event handler's mask, INT 33h AX=000Ch's, and CuteMouse's wheel.
#define MOUSE_MOVED       0x01
#define MOUSE_LEFT_DOWN   0x02
#define MOUSE_LEFT_UP     0x04
#define MOUSE_RIGHT_DOWN  0x08
#define MOUSE_RIGHT_UP    0x10
#define MOUSE_MIDDLE_DOWN 0x20
#define MOUSE_MIDDLE_UP   0x40
#define MOUSE_WHEEL       0x80

#define MOUSE_PROFILES      4   ///< Acceleration profiles, numbered 1 to 4.
#define MOUSE_PROFILE_STEPS 32  ///< Speeds and factors a profile has at most.
#define MOUSE_PROFILE_NAME  16  ///< A profile's name, padded with blanks.
#define MOUSE_FACTOR_ONE    16  ///< A factor of 1, in sixteenths.

#define MOUSE_TEXT_SOFTWARE 0  ///< The text cursor is the cell under it, ANDed with one mask and XORed with the other.
#define MOUSE_TEXT_HARDWARE 1  ///< The text cursor is a block of scan lines, from the first to the last.

    /** The four acceleration profiles, laid out as INT 33h AX=002Bh's buffer. */
    typedef struct
    {
        uint8_t lengths[MOUSE_PROFILES];                       ///< Steps each profile uses.
        uint8_t speeds[MOUSE_PROFILES][MOUSE_PROFILE_STEPS];   ///< Mickeys a thirtieth of a second, rising.
        uint8_t factors[MOUSE_PROFILES][MOUSE_PROFILE_STEPS];  ///< Sixteenths: 16 is as it is, 32 twice as fast.
        char    names[MOUSE_PROFILES][MOUSE_PROFILE_NAME];     ///< Padded with blanks.
    } mouse_profiles;

    /** Presses or releases of a button since they were last asked for, and where the last one was. */
    typedef struct
    {
        uint16_t count;
        int32_t  x, y;
    } mouse_count;

    typedef struct
    {
        // The screen: the virtual coordinates are 0 to width - 1 and 0 to height - 1, rounded down to steps.
        int32_t width, height;
        int32_t step_x, step_y;

        // What programs set.
        int32_t        min_x, max_x, min_y, max_y;  ///< Where the pointer may go.
        int32_t        ratio_x, ratio_y;            ///< Mickeys for 8 pixels.
        int32_t        double_speed;                ///< Mickeys a second above which movement counts twice.
        int32_t        sensitivity_x, sensitivity_y, sensitivity_double;  ///< 1 to 100, 50 being normal.
        mouse_profiles profiles;                                          ///< The acceleration profiles.
        int32_t        profile;                                           ///< The one in use, 1 to 4.
        int32_t        shown;     ///< The cursor shows at 0, and is hidden below.
        bool           excluded;  ///< An area hides the cursor when it goes in.
        int32_t        exclude_left, exclude_top, exclude_right, exclude_bottom;
        uint8_t        text_type;     ///< MOUSE_TEXT_*.
        uint16_t text_and, text_xor;  ///< The masks of a software text cursor, or the scan lines of a hardware one.
        int32_t  hot_x, hot_y;        ///< The graphics cursor's hot spot, from its top left corner.
        uint16_t masks[32];           ///< The graphics cursor: 16 rows of the screen mask, then 16 of the cursor mask.

        // What the mouse did.
        int64_t     fine_x, fine_y;  ///< The position in 1/256 pixels.
        uint8_t     buttons;
        int32_t     mickeys_x, mickeys_y;  ///< Mickeys since they were last asked for.
        int32_t     wheel;                 ///< Wheel steps towards the user since they were last asked for.
        mouse_count presses[MOUSE_BUTTONS], releases[MOUSE_BUTTONS];
    } mouse_state;

    /** Sets everything up for the first time, sensitivity included, for a screen of @p width x @p height. */
    void mouse_state_init(mouse_state *mouse, int32_t width, int32_t height, int32_t step_x, int32_t step_y);

    /**
     * INT 33h AX=0000h's reset: the pointer in the middle of the screen, the cursor hidden and of the default shapes,
     * the whole screen as range, the default mickey ratio and threshold, and no counts. The sensitivity stays.
     */
    void mouse_reset(mouse_state *mouse, int32_t width, int32_t height, int32_t step_x, int32_t step_y);

    /** The screen changed mode: the ranges become the whole new screen and the pointer stays inside it. */
    void mouse_set_screen(mouse_state *mouse, int32_t width, int32_t height, int32_t step_x, int32_t step_y);

    /**
     * The mouse moved @p dx mickeys right, @p dy down and its wheel @p dz steps towards the user, with @p buttons down
     * after it, @p elapsed milliseconds after the last report. Returns the MOUSE_* conditions it raised.
     */
    uint32_t mouse_motion(mouse_state *mouse, int32_t dx, int32_t dy, int32_t dz, uint8_t buttons, uint32_t elapsed);

    /**
     * The pointer moved @p dx pixels right and @p dy down, as the access aids' MouseKeys moves it, with @p buttons down
     * after it: the sensitivity, the mickey ratio and the double speed threshold leave it as it is, and the mickeys
     * count what a mouse would have counted for it. Returns the MOUSE_* conditions it raised.
     */
    uint32_t mouse_motion_pixels(mouse_state *mouse, int32_t dx, int32_t dy, uint8_t buttons);

    /** The position, rounded down to the screen's steps. */
    int32_t mouse_x(const mouse_state *mouse);
    int32_t mouse_y(const mouse_state *mouse);

    /**
     * Moves the pointer to (@p x, @p y), inside the range, as a pointer that knows where it is (a tablet) moves it: the
     * mickeys count what a mouse would have counted for the pixels it went, at the mickey ratio. Returns MOUSE_MOVED
     * when the position changed, otherwise 0.
     */
    uint32_t mouse_move_to(mouse_state *mouse, int32_t x, int32_t y);

    /** Moves the pointer, inside the range. */
    void mouse_set_position(mouse_state *mouse, int32_t x, int32_t y);

    /** The range across or down; the ends may come in either order. */
    void mouse_set_range_x(mouse_state *mouse, int32_t min, int32_t max);
    void mouse_set_range_y(mouse_state *mouse, int32_t min, int32_t max);

    /** Shows the cursor once as many times as it was hidden, and ends an exclusion area. */
    void mouse_show(mouse_state *mouse);
    void mouse_hide(mouse_state *mouse);

    /** Whether the cursor shows. */
    bool mouse_visible(const mouse_state *mouse);

    /** An area the cursor is hidden in, until it is shown again (INT 33h AX=0010h). */
    void mouse_exclude(mouse_state *mouse, int32_t left, int32_t top, int32_t right, int32_t bottom);

    /**
     * Takes button @p button's presses or releases (0 left, 1 right, 2 middle, 3 and 4), and clears them. False for a
     * button that does not exist.
     */
    bool mouse_take_presses(mouse_state *mouse, int button, mouse_count *count);
    bool mouse_take_releases(mouse_state *mouse, int button, mouse_count *count);

    /** Takes the wheel's steps, and clears them. */
    int32_t mouse_take_wheel(mouse_state *mouse);

    /** Takes the mickeys counted, and clears them (INT 33h AX=000Bh). */
    void mouse_take_mickeys(mouse_state *mouse, int32_t *x, int32_t *y);

    /** Sets the mickeys for 8 pixels; values below 1 are taken as 1. */
    void mouse_set_ratio(mouse_state *mouse, int32_t x, int32_t y);

    /** Sets the sensitivity across, down, and of the double speed threshold, each 1 to 100. */
    void mouse_set_sensitivity(mouse_state *mouse, int32_t x, int32_t y, int32_t threshold);

    /** DOS64's acceleration profiles: Normal, which adds nothing, Moderate, Fast and Fastest. */
    void mouse_default_profiles(mouse_profiles *profiles);

    /**
     * Loads acceleration profiles, or DOS64's with NULL, and chooses profile @p active, 1 to 4. A profile's steps past
     * MOUSE_PROFILE_STEPS are not taken. False, and nothing changed, for another number.
     */
    bool mouse_load_profiles(mouse_state *mouse, const mouse_profiles *profiles, int32_t active);

    /** Chooses acceleration profile @p profile, 1 to 4: false for another number. */
    bool mouse_select_profile(mouse_state *mouse, int32_t profile);

    /** The factor, in sixteenths, the profile in use gives @p speed, in mickeys a thirtieth of a second. */
    int32_t mouse_acceleration(const mouse_state *mouse, int32_t speed);

    /** The default graphics cursor, an arrow with its hot spot at its tip, screen mask then cursor mask. */
    void mouse_default_masks(uint16_t masks[32]);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_MOUSE_MOUSE_H