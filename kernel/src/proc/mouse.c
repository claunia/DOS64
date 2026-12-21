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
 * @brief The mouse syscalls, group 0x0C: INT 33h's functions, each with its function number as low byte (D066).
 *
 * The state is the kernel's mouse's (dev/mouse.c), the same for every program, as INT 33h's was. A program's event
 * handler is called at the next safe point after what it waits for happened, as hooks are, and goes when its program
 * ends; so does the cursor that program showed. Up to three alternate handlers, each for its own Shift, Ctrl and Alt
 * keys, are called in place of it while those keys are held, as INT 33h AX=0018h's (D272).
 */

#include <base/string.h>

#include "console/keyboard.h"
#include "core/syscall.h"
#include "dev/mouse.h"
#include "dev/ps2mouse.h"
#include "proc/callback.h"
#include "proc/mouse.h"
#include "proc/process.h"
#include "proc/syscalls.h"

#define SAVE_MAGIC 0x3353554DU  ///< "MUS3", at the start of a saved state.

#define ALTERNATES     3     ///< Alternate handlers at most, as INT 33h AX=0018h had.
#define ALT_CONDITIONS 0x1F  ///< The conditions an alternate handler is called for: moving, and two buttons.
#define ALT_KEYS       (DOS64_MOUSE_ALT_SHIFT | DOS64_MOUSE_ALT_CTRL | DOS64_MOUSE_ALT_ALT)

/// What DOS64_SYS_MOUSE_SAVE writes.
typedef struct
{
    uint32_t    magic;
    uint32_t    size;
    mouse_state state;
} saved_state;

/// The event handler of DOS64_SYS_MOUSE_HANDLER.
static struct
{
    uint64_t owner;  ///< 0 when there is none.
    uint64_t function;
    uint64_t context;
    uint32_t mask;
} handler;

/// The alternate handlers of DOS64_SYS_MOUSE_ALT_HANDLER, each for its keys.
static struct
{
    uint64_t owner;  ///< 0 when free.
    uint64_t function;
    uint64_t context;
    uint32_t mask;
} alternates[ALTERNATES];

static uint64_t cursor_owner;  ///< The program that last reset the mouse or showed the cursor.
static bool     delivering;

static uint64_t current_id(void)
{
    process *p = process_current();

    return p ? p->id : 0;
}

static int64_t sys_reset(syscall_frame *frame)
{
    dos64_mouse_info info;

    (void)frame;
    mouse_reset_state();
    handler.owner = 0;

    for(int i = 0; i < ALTERNATES; i++) alternates[i].owner = 0;
    cursor_owner = current_id();
    mouse_get_info(&info);

    return info.mice ? (info.buttons > 2 ? info.buttons : 2) : 0;
}

static int64_t sys_show(syscall_frame *frame)
{
    (void)frame;
    mouse_show(mouse_begin());
    mouse_end();
    cursor_owner = current_id();
    return 0;
}

static int64_t sys_hide(syscall_frame *frame)
{
    (void)frame;
    mouse_hide(mouse_begin());
    mouse_end();
    return 0;
}

static int64_t sys_status(syscall_frame *frame)
{
    dos64_mouse_status status;
    mouse_state       *m = mouse_begin();

    status.x       = mouse_x(m);
    status.y       = mouse_y(m);
    status.buttons = m->buttons;
    status.wheel   = mouse_take_wheel(m);
    mouse_end();

    return user_write((void *)SYSCALL_ARG0(frame), &status, sizeof(status));
}

static int64_t sys_set_position(syscall_frame *frame)
{
    mouse_set_position(mouse_begin(), (int32_t)SYSCALL_ARG0(frame), (int32_t)SYSCALL_ARG1(frame));
    mouse_end();
    return 0;
}

/** Presses or releases of a button, or the wheel's steps for button -1. */
static int64_t count(syscall_frame *frame, bool presses)
{
    int32_t           button = (int32_t)SYSCALL_ARG0(frame);
    dos64_mouse_count out;
    mouse_count       taken = {0, 0, 0};
    mouse_state      *m     = mouse_begin();
    bool              valid = true;

    if(button == -1)
    {
        out.count = mouse_take_wheel(m);
        taken.x   = mouse_x(m);
        taken.y   = mouse_y(m);
    }
    else
    {
        valid     = presses ? mouse_take_presses(m, button, &taken) : mouse_take_releases(m, button, &taken);
        out.count = taken.count;
    }

    out.x       = taken.x;
    out.y       = taken.y;
    out.buttons = m->buttons;
    mouse_end();

    if(!valid) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    return user_write((void *)SYSCALL_ARG1(frame), &out, sizeof(out));
}

static int64_t sys_presses(syscall_frame *frame) { return count(frame, true); }

static int64_t sys_releases(syscall_frame *frame) { return count(frame, false); }

static int64_t sys_range_x(syscall_frame *frame)
{
    mouse_set_range_x(mouse_begin(), (int32_t)SYSCALL_ARG0(frame), (int32_t)SYSCALL_ARG1(frame));
    mouse_end();
    return 0;
}

static int64_t sys_range_y(syscall_frame *frame)
{
    mouse_set_range_y(mouse_begin(), (int32_t)SYSCALL_ARG0(frame), (int32_t)SYSCALL_ARG1(frame));
    mouse_end();
    return 0;
}

static int64_t sys_graphics_cursor(syscall_frame *frame)
{
    uint16_t masks[32];
    int64_t  status = user_read(masks, (const void *)SYSCALL_ARG2(frame), sizeof(masks));

    if(status < 0) return status;

    mouse_state *m = mouse_begin();

    m->hot_x = (int32_t)SYSCALL_ARG0(frame);
    m->hot_y = (int32_t)SYSCALL_ARG1(frame);
    base_memcpy(m->masks, masks, sizeof(masks));
    mouse_end();
    return 0;
}

static int64_t sys_text_cursor(syscall_frame *frame)
{
    uint64_t type = SYSCALL_ARG0(frame);

    if(type != DOS64_MOUSE_SOFTWARE && type != DOS64_MOUSE_HARDWARE) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    mouse_state *m = mouse_begin();

    m->text_type = type == DOS64_MOUSE_HARDWARE ? MOUSE_TEXT_HARDWARE : MOUSE_TEXT_SOFTWARE;
    m->text_and  = (uint16_t)SYSCALL_ARG1(frame);
    m->text_xor  = (uint16_t)SYSCALL_ARG2(frame);
    mouse_end();
    return 0;
}

static int64_t sys_mickeys(syscall_frame *frame)
{
    int32_t mickeys[2];

    mouse_take_mickeys(mouse_begin(), &mickeys[0], &mickeys[1]);
    mouse_end();

    return user_write((void *)SYSCALL_ARG0(frame), mickeys, sizeof(mickeys));
}

static int64_t sys_handler(syscall_frame *frame)
{
    int32_t steps;

    handler.owner    = SYSCALL_ARG1(frame) ? current_id() : 0;
    handler.function = SYSCALL_ARG1(frame);
    handler.context  = SYSCALL_ARG2(frame);
    handler.mask     = (uint32_t)SYSCALL_ARG0(frame) & 0xFF;

    // What happened before does not count.
    mouse_take_conditions(&steps);
    return 0;
}

static int64_t sys_alt_handler(syscall_frame *frame)
{
    uint32_t mask = (uint32_t)SYSCALL_ARG0(frame) & 0xFF;
    int      free = -1;

    if(!(mask & ALT_KEYS)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    // The handler of the same keys is replaced, or removed.
    for(int i = 0; i < ALTERNATES; i++)
        if(alternates[i].owner && (alternates[i].mask & ALT_KEYS) == (mask & ALT_KEYS))
        {
            alternates[i].owner = 0;
            free                = i;
        }
        else if(!alternates[i].owner && free < 0)
            free = i;

    if(!SYSCALL_ARG1(frame)) return 0;

    if(free < 0) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    alternates[free].owner    = current_id();
    alternates[free].function = SYSCALL_ARG1(frame);
    alternates[free].context  = SYSCALL_ARG2(frame);
    alternates[free].mask     = mask;
    return 0;
}

static int64_t sys_get_alt_handler(syscall_frame *frame)
{
    uint32_t keys = (uint32_t)SYSCALL_ARG0(frame) & ALT_KEYS;

    for(int i = 0; i < ALTERNATES; i++)
        if(alternates[i].owner && (alternates[i].mask & ALT_KEYS) == keys)
        {
            dos64_mouse_alternate out = {alternates[i].mask, 0, alternates[i].function, alternates[i].context};
            int64_t               r   = user_write((void *)SYSCALL_ARG1(frame), &out, sizeof(out));

            return r < 0 ? r : 1;
        }

    return 0;
}

static int64_t sys_rate(syscall_frame *frame)
{
    // INT 33h's rates, 30, 50, 100 and 200 a second, as the nearest PS/2 has.
    static const uint8_t rates[] = {0, 40, 60, 100, 200};
    uint64_t             rate    = SYSCALL_ARG0(frame);

    if(rate >= sizeof(rates)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    ps2mouse_set_rate(rates[rate]);
    return 0;
}

static int64_t sys_cursor(syscall_frame *frame)
{
    mouse_state       *m   = mouse_begin();
    dos64_mouse_cursor out = {m->shown, m->hot_x, m->hot_y};

    mouse_end();
    return user_write((void *)SYSCALL_ARG0(frame), &out, sizeof(out));
}

static int64_t sys_ranges(syscall_frame *frame)
{
    mouse_state       *m   = mouse_begin();
    dos64_mouse_ranges out = {m->min_x, m->min_y, m->max_x, m->max_y, m->width - 1, m->height - 1};

    mouse_end();
    return user_write((void *)SYSCALL_ARG0(frame), &out, sizeof(out));
}

static int64_t sys_set_profiles(syscall_frame *frame)
{
    dos64_mouse_profiles in;
    mouse_profiles       profiles;
    const void          *from = (const void *)SYSCALL_ARG0(frame);

    _Static_assert(sizeof(in) == sizeof(profiles), "INT 33h AX=002Bh's layout");

    if(from)
    {
        int64_t status = user_read(&in, from, sizeof(in));

        if(status < 0) return status;

        base_memcpy(&profiles, &in, sizeof(profiles));
    }

    bool ok = mouse_load_profiles(mouse_begin(), from ? &profiles : NULL, (int32_t)SYSCALL_ARG1(frame));

    mouse_end();
    return ok ? 0 : SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);
}

static int64_t sys_get_profiles(syscall_frame *frame)
{
    mouse_state   *m        = mouse_begin();
    mouse_profiles profiles = m->profiles;
    int32_t        active   = m->profile;

    mouse_end();

    int64_t status = user_write((void *)SYSCALL_ARG0(frame), &profiles, sizeof(profiles));

    return status < 0 ? status : active;
}

static int64_t sys_profile(syscall_frame *frame)
{
    int32_t      profile = (int32_t)SYSCALL_ARG0(frame);
    mouse_state *m       = mouse_begin();
    bool         ok      = !profile || mouse_select_profile(m, profile);
    int32_t      active  = m->profile;

    mouse_end();
    return ok ? active : SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);
}

static int64_t sys_ratio(syscall_frame *frame)
{
    mouse_set_ratio(mouse_begin(), (int32_t)SYSCALL_ARG0(frame), (int32_t)SYSCALL_ARG1(frame));
    mouse_end();
    return 0;
}

static int64_t sys_exclude(syscall_frame *frame)
{
    mouse_exclude(mouse_begin(), (int32_t)SYSCALL_ARG0(frame), (int32_t)SYSCALL_ARG1(frame),
                  (int32_t)SYSCALL_ARG2(frame), (int32_t)SYSCALL_ARG3(frame));
    mouse_end();
    return 0;
}

static int64_t sys_double_speed(syscall_frame *frame)
{
    mouse_state *m = mouse_begin();

    m->double_speed = SYSCALL_ARG0(frame) ? (int32_t)SYSCALL_ARG0(frame) : 64;
    mouse_end();
    return 0;
}

static int64_t sys_state_size(syscall_frame *frame)
{
    (void)frame;
    return (int64_t)sizeof(saved_state);
}

static int64_t sys_save(syscall_frame *frame)
{
    saved_state saved = {SAVE_MAGIC, sizeof(saved_state), {0}};

    saved.state = *mouse_begin();
    mouse_end();

    return user_write((void *)SYSCALL_ARG0(frame), &saved, sizeof(saved));
}

static int64_t sys_restore(syscall_frame *frame)
{
    saved_state saved;
    int64_t     status = user_read(&saved, (const void *)SYSCALL_ARG0(frame), sizeof(saved));

    if(status < 0) return status;

    if(saved.magic != SAVE_MAGIC || saved.size != sizeof(saved)) return SYSCALL_ERROR(DOS64_E_INVALID_DATA);

    mouse_state *m = mouse_begin();

    // The buttons are as the mice hold them now.
    saved.state.buttons = m->buttons;
    *m                  = saved.state;
    mouse_end();
    return 0;
}

static int64_t sys_set_sensitivity(syscall_frame *frame)
{
    mouse_set_sensitivity(mouse_begin(), (int32_t)SYSCALL_ARG0(frame), (int32_t)SYSCALL_ARG1(frame),
                          (int32_t)SYSCALL_ARG2(frame));
    mouse_end();
    return 0;
}

static int64_t sys_get_sensitivity(syscall_frame *frame)
{
    dos64_mouse_sensitivity out;
    mouse_state            *m = mouse_begin();

    out.x            = (uint32_t)m->sensitivity_x;
    out.y            = (uint32_t)m->sensitivity_y;
    out.double_speed = (uint32_t)m->sensitivity_double;
    mouse_end();

    return user_write((void *)SYSCALL_ARG0(frame), &out, sizeof(out));
}

static int64_t sys_disable(syscall_frame *frame)
{
    (void)frame;
    mouse_enable(false);
    return 0;
}

static int64_t sys_enable(syscall_frame *frame)
{
    (void)frame;
    mouse_enable(true);
    return 0;
}

static int64_t sys_info(syscall_frame *frame)
{
    dos64_mouse_info info;

    mouse_get_info(&info);

    return user_write((void *)SYSCALL_ARG0(frame), &info, sizeof(info));
}

/** The keys held, as an alternate handler's mask has them. */
static uint32_t keys_held(void)
{
    uint32_t flags = keyboard_shift_flags();

    return (flags & KBD_SHIFT ? DOS64_MOUSE_ALT_SHIFT : 0) | (flags & KBD_CTRL ? DOS64_MOUSE_ALT_CTRL : 0) |
           (flags & KBD_ALT ? DOS64_MOUSE_ALT_ALT : 0);
}

void mouse_deliver(void)
{
    int32_t  steps;
    uint32_t conditions = mouse_take_conditions(&steps);

    if(delivering || !conditions) return;

    // The alternate handler of the keys held, when there is one, in place of the event handler.
    uint64_t owner_id = handler.owner, function = handler.function, context = handler.context;
    uint32_t taken = conditions & handler.mask;
    uint32_t keys  = keys_held();

    for(int i = 0; i < ALTERNATES && keys; i++)
        if(alternates[i].owner && (alternates[i].mask & ALT_KEYS) == keys)
        {
            owner_id = alternates[i].owner;
            function = alternates[i].function;
            context  = alternates[i].context;
            taken    = conditions & alternates[i].mask & ALT_CONDITIONS;
            taken    = taken ? taken | keys : 0;
            break;
        }

    if(!owner_id || !taken) return;

    process *owner = process_find(owner_id);

    if(!owner) return;

    mouse_state *m        = mouse_begin();
    uint64_t     event    = taken | (uint64_t)m->buttons << 16 | (uint64_t)(uint32_t)steps << 32;
    uint64_t     position = (uint32_t)mouse_x(m) | (uint64_t)(uint32_t)mouse_y(m) << 32;
    uint64_t     mickeys  = (uint32_t)m->mickeys_x | (uint64_t)(uint32_t)m->mickeys_y << 32;
    bool         returned;

    mouse_end();

    delivering = true;
    callback_call(owner, function, context, event, position, mickeys, &returned);
    delivering = false;
}

void mouse_process_ended(uint64_t process_id)
{
    if(handler.owner == process_id) handler.owner = 0;

    for(int i = 0; i < ALTERNATES; i++)
        if(alternates[i].owner == process_id) alternates[i].owner = 0;

    // A program that ended without hiding its cursor, as one that failed may.
    if(cursor_owner == process_id)
    {
        cursor_owner         = 0;
        mouse_begin()->shown = -1;
        mouse_end();
    }
}

void mouse_syscalls_init(void)
{
    syscall_register(DOS64_SYS_MOUSE_RESET, sys_reset);
    syscall_register(DOS64_SYS_MOUSE_SHOW, sys_show);
    syscall_register(DOS64_SYS_MOUSE_HIDE, sys_hide);
    syscall_register(DOS64_SYS_MOUSE_STATUS, sys_status);
    syscall_register(DOS64_SYS_MOUSE_SET_POSITION, sys_set_position);
    syscall_register(DOS64_SYS_MOUSE_PRESSES, sys_presses);
    syscall_register(DOS64_SYS_MOUSE_RELEASES, sys_releases);
    syscall_register(DOS64_SYS_MOUSE_RANGE_X, sys_range_x);
    syscall_register(DOS64_SYS_MOUSE_RANGE_Y, sys_range_y);
    syscall_register(DOS64_SYS_MOUSE_GRAPHICS_CURSOR, sys_graphics_cursor);
    syscall_register(DOS64_SYS_MOUSE_TEXT_CURSOR, sys_text_cursor);
    syscall_register(DOS64_SYS_MOUSE_MICKEYS, sys_mickeys);
    syscall_register(DOS64_SYS_MOUSE_HANDLER, sys_handler);
    syscall_register(DOS64_SYS_MOUSE_RATIO, sys_ratio);
    syscall_register(DOS64_SYS_MOUSE_EXCLUDE, sys_exclude);
    syscall_register(DOS64_SYS_MOUSE_DOUBLE_SPEED, sys_double_speed);
    syscall_register(DOS64_SYS_MOUSE_STATE_SIZE, sys_state_size);
    syscall_register(DOS64_SYS_MOUSE_SAVE, sys_save);
    syscall_register(DOS64_SYS_MOUSE_RESTORE, sys_restore);
    syscall_register(DOS64_SYS_MOUSE_SET_SENSITIVITY, sys_set_sensitivity);
    syscall_register(DOS64_SYS_MOUSE_GET_SENSITIVITY, sys_get_sensitivity);
    syscall_register(DOS64_SYS_MOUSE_DISABLE, sys_disable);
    syscall_register(DOS64_SYS_MOUSE_ENABLE, sys_enable);
    syscall_register(DOS64_SYS_MOUSE_SOFT_RESET, sys_reset);
    syscall_register(DOS64_SYS_MOUSE_INFO, sys_info);
    syscall_register(DOS64_SYS_MOUSE_ALT_HANDLER, sys_alt_handler);
    syscall_register(DOS64_SYS_MOUSE_GET_ALT_HANDLER, sys_get_alt_handler);
    syscall_register(DOS64_SYS_MOUSE_RATE, sys_rate);
    syscall_register(DOS64_SYS_MOUSE_CURSOR, sys_cursor);
    syscall_register(DOS64_SYS_MOUSE_SET_PROFILES, sys_set_profiles);
    syscall_register(DOS64_SYS_MOUSE_GET_PROFILES, sys_get_profiles);
    syscall_register(DOS64_SYS_MOUSE_PROFILE, sys_profile);
    syscall_register(DOS64_SYS_MOUSE_RANGES, sys_ranges);
}