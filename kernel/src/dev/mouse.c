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
 * @file mouse.c
 * @brief The kernel's mouse: the pointer every mouse driver moves, and its cursor on the screen (D066).
 */

#include <base/string.h>

#include "arch/cpu.h"
#include "console/graphics.h"
#include "console/keyboard.h"
#include "console/screen.h"
#include "core/log.h"
#include "core/powersave.h"
#include "dev/mouse.h"
#include "dev/ps2mouse.h"
#include "dev/timer.h"

#define INTERFACE_VERSION 0x0820  ///< INT 33h AX=0024h's, of the Microsoft driver whose functions DOS64 has.

typedef struct
{
    bool        present;
    const char *name;
    uint8_t     kind, irq, buttons;
    bool        wheel;
    uint32_t    down;  ///< Its buttons down.
    uint32_t    x, y;  ///< Where an absolute device last put the pointer.
} device;

static mouse_state       state;
static device            devices[MOUSE_DEVICES];
static bool              enabled = true;
static bool              ready;       ///< mouse_init has given the state its screen: reports before it are dropped.
static volatile uint32_t conditions;  ///< Raised since mouse_take_conditions().
static volatile int32_t  wheel;       ///< Steps since mouse_take_conditions().
static uint64_t          last_report;
static uint64_t          saved_flags;

/// The screen the state was set for: the virtual size and steps follow from it.
static struct
{
    bool     graphics, native;
    uint32_t width, height;
} shape;

/** The virtual screen of the mode shown: its size and the steps positions are rounded to. */
static void virtual_screen(int32_t *width, int32_t *height, int32_t *step_x, int32_t *step_y)
{
    if(graphics_active())
    {
        uint32_t w = graphics_width();

        // Modes 320 pixels wide count 640 across, as on Microsoft's driver.
        *width  = (int32_t)(w <= 320 ? w * 2 : w);
        *step_x = w <= 320 ? 2 : 1;
        *height = (int32_t)graphics_height();
        *step_y = 1;
        return;
    }

    uint32_t columns = screen_columns() ? screen_columns() : 80;

    *width  = 640;
    *step_x = (int32_t)(640 / columns);
    *height = (int32_t)(screen_rows() ? screen_rows() : 25) * 8;
    *step_y = 8;
}

/** Follows a change of mode: the ranges become the new screen. */
static void follow_mode(void)
{
    bool     graphics = graphics_active(), native = graphics && graphics_native();
    uint32_t width  = graphics ? graphics_width() : screen_columns(),
             height = graphics ? graphics_height() : screen_rows();

    if(graphics == shape.graphics && native == shape.native && width == shape.width && height == shape.height) return;

    int32_t w, h, sx, sy;

    shape.graphics = graphics;
    shape.native   = native;
    shape.width    = width;
    shape.height   = height;
    virtual_screen(&w, &h, &sx, &sy);
    mouse_set_screen(&state, w, h, sx, sy);
}

/** Draws the cursor where the state says, or takes it away. */
static void show_cursor(void)
{
    bool    shown = enabled && mouse_visible(&state);
    int32_t x = mouse_x(&state), y = mouse_y(&state);

    if(!shape.graphics)
    {
        screen_set_pointer(shown, (uint32_t)(x / state.step_x), (uint32_t)(y / 8),
                           state.text_type == MOUSE_TEXT_HARDWARE, state.text_and, state.text_xor);
        graphics_set_pointer(false, 0, 0, NULL);
        return;
    }

    screen_set_pointer(false, 0, 0, false, 0, 0);

    // Programs drawing on the display itself draw their own cursor.
    if(shape.native)
    {
        graphics_set_pointer(false, 0, 0, NULL);
        return;
    }

    int32_t px = x * (int32_t)graphics_width() / state.width;

    graphics_set_pointer(shown, px - state.hot_x, y - state.hot_y, state.masks);
}

int mouse_register(const char *name, uint8_t kind, uint8_t irq, uint8_t buttons, bool wheel)
{
    uint64_t flags = cpu_save_flags_and_disable();

    for(int i = 0; i < MOUSE_DEVICES; i++)
        if(!devices[i].present)
        {
            devices[i] = (device){true, name, kind, irq, buttons, wheel, 0};
            cpu_restore_flags(flags);
            klog("mouse", "%s: %u buttons%s", name, buttons, wheel ? " and a wheel" : "");
            return i;
        }

    cpu_restore_flags(flags);
    return -1;
}

void mouse_unregister(int device)
{
    if(device < 0 || device >= MOUSE_DEVICES || !devices[device].present) return;

    mouse_report(device, 0, 0, 0, 0);
    devices[device].present = false;
}

/** How a report moves the pointer. */
typedef enum
{
    MOVE_MICKEYS,   ///< By dx and dy mickeys.
    MOVE_ABSOLUTE,  ///< To (x / x_range, y / y_range).
    MOVE_PIXELS,    ///< By dx and dy pixels.
} move_kind;

/** Moves the pointer as @p kind says, with the wheel's @p dz steps and the mouse's @p buttons down. */
static void report(int device, move_kind kind, int32_t dx, int32_t dy, uint32_t x, uint32_t x_range, uint32_t y,
                   uint32_t y_range, int32_t dz, uint32_t buttons)
{
    if(device < 0 || device >= MOUSE_DEVICES || !devices[device].present) return;

    uint64_t flags = cpu_save_flags_and_disable();
    uint64_t now   = timer_ticks();
    uint32_t down  = 0;

    // A movement, a turn of the wheel or a button is a use, for the power timers (D406); a report of none is not.
    if(dx || dy || dz || buttons != devices[device].down ||
       (kind == MOVE_ABSOLUTE && (x != devices[device].x || y != devices[device].y)))
        power_input();

    devices[device].down = buttons;

    if(kind == MOVE_ABSOLUTE)
    {
        devices[device].x = x;
        devices[device].y = y;
    }

    // The access aids' TimeOut waits until neither the keys nor the mice are used.
    keyboard_mouse_used();

    for(int i = 0; i < MOUSE_DEVICES; i++)
        if(devices[i].present) down |= devices[i].down;

    // A USB mouse can report while the kernel starts, before the state knows the screen it divides by.
    if(enabled && ready)
    {
        follow_mode();

        if(kind == MOVE_ABSOLUTE)
        {
            conditions |= mouse_move_to(&state,
                                        (int32_t)((uint64_t)(x < x_range ? x : x_range) * (uint32_t)(state.width - 1) /
                                                  (x_range ? x_range : 1)),
                                        (int32_t)((uint64_t)(y < y_range ? y : y_range) * (uint32_t)(state.height - 1) /
                                                  (y_range ? y_range : 1)));
        }

        if(kind == MOVE_PIXELS)
            conditions |= mouse_motion_pixels(&state, dx, dy, (uint8_t)down);
        else
            conditions |= mouse_motion(&state, dx, dy, dz, (uint8_t)down, (uint32_t)(now - last_report));

        wheel += dz;
        show_cursor();
    }

    last_report = now;
    cpu_restore_flags(flags);
}

void mouse_report(int device, int32_t dx, int32_t dy, int32_t dz, uint32_t buttons)
{ report(device, MOVE_MICKEYS, dx, dy, 0, 0, 0, 0, dz, buttons); }

void mouse_report_absolute(int device, uint32_t x, uint32_t x_range, uint32_t y, uint32_t y_range, int32_t dz,
                           uint32_t buttons)
{ report(device, MOVE_ABSOLUTE, 0, 0, x, x_range, y, y_range, dz, buttons); }

void mouse_report_pixels(int device, int32_t dx, int32_t dy, uint32_t buttons)
{ report(device, MOVE_PIXELS, dx, dy, 0, 0, 0, 0, 0, buttons); }

void mouse_position(int32_t *x, int32_t *y)
{
    uint64_t flags = cpu_save_flags_and_disable();

    *x = mouse_x(&state);
    *y = mouse_y(&state);
    cpu_restore_flags(flags);
}

mouse_state *mouse_begin(void)
{
    uint64_t flags = cpu_save_flags_and_disable();

    saved_flags = flags;
    follow_mode();
    return &state;
}

void mouse_end(void)
{
    show_cursor();
    cpu_restore_flags(saved_flags);
}

void mouse_reset_state(void)
{
    int32_t w, h, sx, sy;

    mouse_begin();
    shape.graphics = graphics_active();
    shape.native   = shape.graphics && graphics_native();
    shape.width    = shape.graphics ? graphics_width() : screen_columns();
    shape.height   = shape.graphics ? graphics_height() : screen_rows();
    virtual_screen(&w, &h, &sx, &sy);
    mouse_reset(&state, w, h, sx, sy);
    conditions = 0;
    wheel      = 0;
    mouse_end();
}

void mouse_enable(bool on)
{
    mouse_begin();
    enabled = on;
    mouse_end();
}

void mouse_get_info(dos64_mouse_info *info)
{
    base_memset(info, 0, sizeof(*info));

    mouse_begin();
    info->version = INTERFACE_VERSION;
    info->enabled = enabled;
    info->width   = state.width;
    info->height  = state.height;

    for(int i = 0; i < MOUSE_DEVICES; i++)
    {
        if(!devices[i].present) continue;

        if(!info->mice++)
        {
            info->type = devices[i].kind;
            info->irq  = devices[i].irq;
        }

        if(devices[i].buttons > info->buttons) info->buttons = devices[i].buttons;
        if(devices[i].wheel) info->wheel = 1;
    }

    mouse_end();
}

uint32_t mouse_take_conditions(int32_t *steps)
{
    uint64_t flags = cpu_save_flags_and_disable();
    uint32_t taken = conditions;

    *steps     = wheel;
    conditions = 0;
    wheel      = 0;
    cpu_restore_flags(flags);
    return taken;
}

bool mouse_init(void)
{
    int32_t w, h, sx, sy;

    follow_mode();
    virtual_screen(&w, &h, &sx, &sy);
    mouse_state_init(&state, w, h, sx, sy);
    ready = true;

    return ps2mouse_init();
}