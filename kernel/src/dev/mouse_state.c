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
 * @file mouse_state.c
 * @brief A mouse driver's state as INT 33h programs see it.
 */

#include <stddef.h>

#include "dev/mouse_state.h"

#define FINE              256  ///< Steps of fine_x and fine_y in a pixel.
#define NORMAL            50   ///< The sensitivity at which mickeys count as they are.
#define DEFAULT_RATIO_X   8
#define DEFAULT_RATIO_Y   16
#define DEFAULT_THRESHOLD 64
#define SHORTEST_REPORT   10  ///< Milliseconds: reports closer than this were held up on the way, not faster.

/// The default text cursor: the cell keeps its character and blink bit, and its colours are inverted.
#define DEFAULT_TEXT_AND 0x77FF
#define DEFAULT_TEXT_XOR 0x7700

/// The white part of the default graphics cursor, an arrow with a tail, bit 15 being the leftmost pixel. Its black
/// outline is the arrow grown by a pixel each way.
static const uint16_t arrow[16] = {0x0000, 0x4000, 0x6000, 0x7000, 0x7800, 0x7C00, 0x7E00, 0x7F00,
                                   0x7F80, 0x7C00, 0x6C00, 0x4600, 0x0600, 0x0300, 0x0300, 0x0000};

void mouse_default_masks(uint16_t masks[32])
{
    for(int row = 0; row < 16; row++)
    {
        uint16_t outline = 0;

        for(int near = row - 1; near <= row + 1; near++)
            if(near >= 0 && near < 16) outline |= (uint16_t)(arrow[near] | arrow[near] << 1 | arrow[near] >> 1);

        masks[row]      = (uint16_t)~outline;
        masks[16 + row] = arrow[row];
    }
}

static int32_t clamp(int32_t value, int32_t min, int32_t max) { return value < min ? min : value > max ? max : value; }

/** Keeps the pointer inside the range. */
static void keep_inside(mouse_state *m)
{
    int64_t low_x = (int64_t)m->min_x * FINE, high_x = (int64_t)m->max_x * FINE + FINE - 1;
    int64_t low_y = (int64_t)m->min_y * FINE, high_y = (int64_t)m->max_y * FINE + FINE - 1;

    if(m->fine_x < low_x) m->fine_x = low_x;
    if(m->fine_x > high_x) m->fine_x = high_x;
    if(m->fine_y < low_y) m->fine_y = low_y;
    if(m->fine_y > high_y) m->fine_y = high_y;
}

/** @p value rounded down to a multiple of @p step. */
static int32_t round_down(int32_t value, int32_t step)
{
    if(step <= 1) return value;

    int32_t rest = value % step;

    return value - (rest < 0 ? rest + step : rest);
}

int32_t mouse_x(const mouse_state *m) { return round_down((int32_t)(m->fine_x / FINE), m->step_x); }

int32_t mouse_y(const mouse_state *m) { return round_down((int32_t)(m->fine_y / FINE), m->step_y); }

void mouse_set_screen(mouse_state *m, int32_t width, int32_t height, int32_t step_x, int32_t step_y)
{
    m->width  = width > 0 ? width : 1;
    m->height = height > 0 ? height : 1;
    m->step_x = step_x > 0 ? step_x : 1;
    m->step_y = step_y > 0 ? step_y : 1;
    m->min_x  = 0;
    m->max_x  = m->width - 1;
    m->min_y  = 0;
    m->max_y  = m->height - 1;
    keep_inside(m);
}

void mouse_reset(mouse_state *m, int32_t width, int32_t height, int32_t step_x, int32_t step_y)
{
    mouse_set_screen(m, width, height, step_x, step_y);
    mouse_set_position(m, m->width / 2, m->height / 2);

    m->ratio_x      = DEFAULT_RATIO_X;
    m->ratio_y      = DEFAULT_RATIO_Y;
    m->double_speed = DEFAULT_THRESHOLD;
    m->shown        = -1;
    m->excluded     = false;
    m->text_type    = MOUSE_TEXT_SOFTWARE;
    m->text_and     = DEFAULT_TEXT_AND;
    m->text_xor     = DEFAULT_TEXT_XOR;
    m->hot_x        = 1;
    m->hot_y        = 1;
    m->mickeys_x    = 0;
    m->mickeys_y    = 0;
    m->wheel        = 0;

    mouse_default_masks(m->masks);

    for(int i = 0; i < MOUSE_BUTTONS; i++)
    {
        m->presses[i]  = (mouse_count){0, 0, 0};
        m->releases[i] = (mouse_count){0, 0, 0};
    }
}

void mouse_default_profiles(mouse_profiles *p)
{
    // DOS64's own curves: none, then ever more speed as the mouse moves faster.
    static const struct
    {
        const char *name;
        uint8_t     length;
        uint8_t     speeds[4], factors[4];
    } defaults[MOUSE_PROFILES] = {
        {  "Normal", 0,           {0},              {0}},
        {"Moderate", 3, {4, 8, 16, 0},  {20, 24, 28, 0}},
        {    "Fast", 4, {2, 4, 8, 16}, {20, 28, 36, 48}},
        { "Fastest", 4, {1, 3, 6, 12}, {24, 36, 48, 64}},
    };

    for(int i = 0; i < MOUSE_PROFILES; i++)
    {
        p->lengths[i] = defaults[i].length;

        // Unused steps hold 7Fh and a factor of 1, as MS Mouse's tables do.
        for(int s = 0; s < MOUSE_PROFILE_STEPS; s++)
        {
            p->speeds[i][s]  = s < defaults[i].length ? defaults[i].speeds[s] : 0x7F;
            p->factors[i][s] = s < defaults[i].length ? defaults[i].factors[s] : MOUSE_FACTOR_ONE;
        }

        for(int c = 0; c < MOUSE_PROFILE_NAME; c++) p->names[i][c] = ' ';

        for(int c = 0; defaults[i].name[c]; c++) p->names[i][c] = defaults[i].name[c];
    }
}

bool mouse_load_profiles(mouse_state *m, const mouse_profiles *profiles, int32_t active)
{
    if(active < 1 || active > MOUSE_PROFILES) return false;

    if(profiles)
        m->profiles = *profiles;
    else
        mouse_default_profiles(&m->profiles);

    for(int i = 0; i < MOUSE_PROFILES; i++)
        if(m->profiles.lengths[i] > MOUSE_PROFILE_STEPS) m->profiles.lengths[i] = MOUSE_PROFILE_STEPS;

    m->profile = active;
    return true;
}

bool mouse_select_profile(mouse_state *m, int32_t profile)
{
    if(profile < 1 || profile > MOUSE_PROFILES) return false;

    m->profile = profile;
    return true;
}

int32_t mouse_acceleration(const mouse_state *m, int32_t speed)
{
    const int i      = m->profile - 1;
    int32_t   factor = MOUSE_FACTOR_ONE;

    // The factor of the last step the speed has reached.
    for(int s = 0; s < m->profiles.lengths[i] && speed >= m->profiles.speeds[i][s]; s++)
        factor = m->profiles.factors[i][s];

    return factor;
}

void mouse_state_init(mouse_state *m, int32_t width, int32_t height, int32_t step_x, int32_t step_y)
{
    mouse_load_profiles(m, NULL, 1);
    m->sensitivity_x      = NORMAL;
    m->sensitivity_y      = NORMAL;
    m->sensitivity_double = NORMAL;
    m->buttons            = 0;
    m->fine_x             = 0;
    m->fine_y             = 0;
    mouse_reset(m, width, height, step_x, step_y);
}

/** Whether the pointer is inside the exclusion area. */
static bool in_exclusion(const mouse_state *m)
{
    int32_t x = mouse_x(m), y = mouse_y(m);

    return x >= m->exclude_left && x <= m->exclude_right && y >= m->exclude_top && y <= m->exclude_bottom;
}

static int32_t magnitude(int32_t value) { return value < 0 ? -value : value; }

static uint32_t buttons_change(mouse_state *m, uint8_t buttons);

uint32_t mouse_motion(mouse_state *m, int32_t dx, int32_t dy, int32_t dz, uint8_t buttons, uint32_t elapsed)
{
    uint32_t conditions = 0;

    if(dx || dy)
    {
        int64_t speed =
            (int64_t)(magnitude(dx) + magnitude(dy)) * 1000 / (elapsed > SHORTEST_REPORT ? elapsed : SHORTEST_REPORT);
        int64_t threshold = (int64_t)m->double_speed * NORMAL / m->sensitivity_double;
        int64_t sx = (int64_t)dx * m->sensitivity_x, sy = (int64_t)dy * m->sensitivity_y;

        if(speed > threshold)
        {
            sx *= 2;
            sy *= 2;
        }

        // The acceleration profile's factor, for the speed in mickeys a thirtieth of a second.
        int32_t factor = mouse_acceleration(m, (int32_t)(speed / 30 < 0x7F ? speed / 30 : 0x7F));

        sx = sx * factor / MOUSE_FACTOR_ONE;
        sy = sy * factor / MOUSE_FACTOR_ONE;

        m->mickeys_x += dx;
        m->mickeys_y += dy;
        m->fine_x += sx * 8 * FINE / ((int64_t)NORMAL * m->ratio_x);
        m->fine_y += sy * 8 * FINE / ((int64_t)NORMAL * m->ratio_y);
        keep_inside(m);
        conditions |= MOUSE_MOVED;

        if(m->excluded && in_exclusion(m))
        {
            m->excluded = false;
            m->shown--;
        }
    }

    conditions |= buttons_change(m, buttons);

    if(dz)
    {
        m->wheel += dz;
        conditions |= MOUSE_WHEEL;
    }

    return conditions;
}

/** The buttons down now: their presses and releases counted, and the conditions they raise. */
static uint32_t buttons_change(mouse_state *m, uint8_t buttons)
{
    uint32_t conditions = 0;

    for(int i = 0; i < MOUSE_BUTTONS; i++)
    {
        uint8_t bit = (uint8_t)(1 << i);

        if((buttons ^ m->buttons) & bit)
        {
            bool         down  = buttons & bit;
            mouse_count *count = down ? &m->presses[i] : &m->releases[i];

            count->count++;
            count->x = mouse_x(m);
            count->y = mouse_y(m);

            // Left, right and middle have two bits each, down then up.
            if(i < 3) conditions |= (uint32_t)(down ? MOUSE_LEFT_DOWN : MOUSE_LEFT_UP) << (2 * i);
        }
    }

    m->buttons = buttons;
    return conditions;
}

uint32_t mouse_motion_pixels(mouse_state *m, int32_t dx, int32_t dy, uint8_t buttons)
{
    uint32_t conditions = 0;

    if(dx || dy)
    {
        // The mickeys a mouse would have counted for it, at the program's ratio.
        m->mickeys_x += dx * m->ratio_x / 8;
        m->mickeys_y += dy * m->ratio_y / 8;
        m->fine_x += (int64_t)dx * FINE;
        m->fine_y += (int64_t)dy * FINE;
        keep_inside(m);
        conditions |= MOUSE_MOVED;

        if(m->excluded && in_exclusion(m))
        {
            m->excluded = false;
            m->shown--;
        }
    }

    return conditions | buttons_change(m, buttons);
}

uint32_t mouse_move_to(mouse_state *m, int32_t x, int32_t y)
{
    int32_t before_x = mouse_x(m), before_y = mouse_y(m);
    int64_t fine_x = m->fine_x, fine_y = m->fine_y;

    mouse_set_position(m, x, y);

    // The mickeys a mouse would have counted for the pixels the pointer went, at the program's ratio, so that a program
    // following the mickeys, as the VDM's mouse driver does, sees a tablet's pen move.
    int64_t dx = (m->fine_x - fine_x) / FINE, dy = (m->fine_y - fine_y) / FINE;

    m->mickeys_x += (int32_t)(dx * m->ratio_x / 8);
    m->mickeys_y += (int32_t)(dy * m->ratio_y / 8);

    if(mouse_x(m) == before_x && mouse_y(m) == before_y) return 0;

    if(m->excluded && in_exclusion(m))
    {
        m->excluded = false;
        m->shown--;
    }

    return MOUSE_MOVED;
}

void mouse_set_position(mouse_state *m, int32_t x, int32_t y)
{
    m->fine_x = (int64_t)x * FINE;
    m->fine_y = (int64_t)y * FINE;
    keep_inside(m);
}

void mouse_set_range_x(mouse_state *m, int32_t min, int32_t max)
{
    m->min_x = min < max ? min : max;
    m->max_x = min < max ? max : min;
    keep_inside(m);
}

void mouse_set_range_y(mouse_state *m, int32_t min, int32_t max)
{
    m->min_y = min < max ? min : max;
    m->max_y = min < max ? max : min;
    keep_inside(m);
}

void mouse_show(mouse_state *m)
{
    m->excluded = false;

    if(m->shown < 0) m->shown++;
}

void mouse_hide(mouse_state *m) { m->shown--; }

bool mouse_visible(const mouse_state *m) { return m->shown >= 0; }

void mouse_exclude(mouse_state *m, int32_t left, int32_t top, int32_t right, int32_t bottom)
{
    m->exclude_left   = left < right ? left : right;
    m->exclude_right  = left < right ? right : left;
    m->exclude_top    = top < bottom ? top : bottom;
    m->exclude_bottom = top < bottom ? bottom : top;

    if(in_exclusion(m))
        m->shown--;
    else
        m->excluded = true;
}

static bool take(mouse_count *counts, int button, mouse_count *count)
{
    if(button < 0 || button >= MOUSE_BUTTONS) return false;

    *count               = counts[button];
    counts[button].count = 0;
    return true;
}

bool mouse_take_presses(mouse_state *m, int button, mouse_count *count) { return take(m->presses, button, count); }

bool mouse_take_releases(mouse_state *m, int button, mouse_count *count) { return take(m->releases, button, count); }

int32_t mouse_take_wheel(mouse_state *m)
{
    int32_t steps = m->wheel;

    m->wheel = 0;
    return steps;
}

void mouse_take_mickeys(mouse_state *m, int32_t *x, int32_t *y)
{
    *x           = m->mickeys_x;
    *y           = m->mickeys_y;
    m->mickeys_x = 0;
    m->mickeys_y = 0;
}

void mouse_set_ratio(mouse_state *m, int32_t x, int32_t y)
{
    m->ratio_x = x < 1 ? 1 : x;
    m->ratio_y = y < 1 ? 1 : y;
}

void mouse_set_sensitivity(mouse_state *m, int32_t x, int32_t y, int32_t threshold)
{
    m->sensitivity_x      = clamp(x, 1, 100);
    m->sensitivity_y      = clamp(y, 1, 100);
    m->sensitivity_double = clamp(threshold, 1, 100);
}