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
 * @file access.c
 * @brief The keyboard's access aids, after AccessDOS: StickyKeys and ToggleKeys.
 *
 * StickyKeys lets Shift, Ctrl and Alt be pressed one at a time. A modifier pressed once is latched: it is down for
 * the next key that is not a modifier, and let go after it. Pressed twice it is locked, down until it is pressed a
 * third time. A modifier held while another key is pressed is a chord, as without StickyKeys, and is let go with its
 * own release. Shift pressed five times in a row, with no other key between, turns StickyKeys on and off, and two
 * keys pressed at once turn it off when the settings say so. The keyboard's repeats of a modifier held down are not
 * presses.
 *
 * ToggleKeys sounds a high beep when Caps Lock, Num Lock or Scroll Lock turns its lock on, and a low one when it turns
 * it off, as the layout keeps them; Num Lock held for five seconds turns it on and off.
 */

#include "console/access.h"

static const uint8_t modifier_keys[ACCESS_MODIFIERS] = {KEY_LEFT_SHIFT, KEY_RIGHT_SHIFT, KEY_LEFT_CTRL,
                                                        KEY_RIGHT_CTRL, KEY_LEFT_ALT,    KEY_RIGHT_ALT};

#define SHIFT_TIMES   5     ///< Shift pressed this many times in a row turns StickyKeys on and off.
#define NUM_LOCK_HOLD 5000  ///< Milliseconds Num Lock is held to turn ToggleKeys on and off.

void access_defaults(access_settings *settings)
{
    *settings = (access_settings){.sticky                = false,
                                  .sticky_sound_on_off   = true,
                                  .sticky_sound_modifier = true,
                                  .sticky_click          = false,
                                  .sticky_two_keys_off   = true,
                                  .sticky_lock           = true,
                                  .toggle                = false,
                                  .toggle_sound_on_off   = true};
}

void access_init(access_filter *filter, access_key_function key, access_sound_function sound, access_lock_function lock,
                 void *context)
{
    *filter = (access_filter){.key = key, .sound = sound, .lock = lock, .context = context};
    access_defaults(&filter->settings);
}

static int modifier_index(uint8_t key)
{
    for(int i = 0; i < ACCESS_MODIFIERS; i++)
        if(modifier_keys[i] == key) return i;

    return -1;
}

static bool is_down(const access_filter *f, uint8_t key) { return f->down[key >> 3] & (1u << (key & 7)); }

static void set_down(access_filter *f, uint8_t key, bool down)
{
    if(down)
        f->down[key >> 3] |= (uint8_t)(1u << (key & 7));
    else
        f->down[key >> 3] &= (uint8_t)~(1u << (key & 7));
}

/** Whether a key other than @p key is held on the keyboard. */
static bool other_down(const access_filter *f, uint8_t key)
{
    for(unsigned i = 0; i < sizeof(f->down); i++)
    {
        uint8_t bits = f->down[i];

        if(i == (unsigned)(key >> 3)) bits &= (uint8_t)~(1u << (key & 7));
        if(bits) return true;
    }

    return false;
}

static bool is_lock_key(uint8_t key) { return key == KEY_CAPS_LOCK || key == KEY_NUM_LOCK || key == KEY_SCROLL_LOCK; }

static void sound(access_filter *f, access_sound s);

/** Passes a key event on; with ToggleKeys, a lock key the layout turned on or off beeps. */
static void pass(access_filter *f, uint8_t key, bool released)
{
    bool toggle = f->settings.toggle && !released && is_lock_key(key) && f->lock;
    bool before = toggle && f->lock(f->context, key);

    f->key(f->context, (kbd_event){.key = key, .released = released});

    if(!toggle) return;

    bool after = f->lock(f->context, key);

    if(after != before) sound(f, after ? ACCESS_SOUND_HIGH : ACCESS_SOUND_LOW);
}

static void sound(access_filter *f, access_sound s)
{
    if(f->sound) f->sound(f->context, s);
}

static void modifier_sound(access_filter *f, access_sound s)
{
    if(f->settings.sticky_sound_modifier) sound(f, s);
}

/** Lets go of every modifier StickyKeys holds down, except those still held on the keyboard. */
static void drop_modifiers(access_filter *f)
{
    for(int i = 0; i < ACCESS_MODIFIERS; i++)
    {
        if(f->modifiers[i] != ACCESS_MODIFIER_UP && !is_down(f, modifier_keys[i])) pass(f, modifier_keys[i], true);

        f->modifiers[i]       = ACCESS_MODIFIER_UP;
        f->used_held[i]       = false;
        f->swallow_release[i] = false;
    }
}

static void sticky_switch(access_filter *f, bool on)
{
    if(!on) drop_modifiers(f);

    f->settings.sticky = on;

    if(f->settings.sticky_sound_on_off) sound(f, on ? ACCESS_SOUND_ON : ACCESS_SOUND_OFF);
}

void access_set(access_filter *filter, const access_settings *settings)
{
    if(filter->settings.sticky && !settings->sticky) drop_modifiers(filter);

    filter->settings = *settings;
}

/** A modifier pressed or let go on the keyboard while StickyKeys is on. */
static void sticky_modifier(access_filter *f, int m, bool released)
{
    uint8_t key = modifier_keys[m];

    if(released)
    {
        // The release of a press StickyKeys took is its own, unless the modifier was held for a chord.
        if(!f->swallow_release[m])
            pass(f, key, true);
        else
        {
            f->swallow_release[m] = false;

            if(f->modifiers[m] == ACCESS_MODIFIER_LATCHED && f->used_held[m])
            {
                f->modifiers[m] = ACCESS_MODIFIER_UP;
                pass(f, key, true);
            }
        }

        f->used_held[m] = false;
        return;
    }

    f->swallow_release[m] = true;
    f->used_held[m]       = false;

    switch(f->modifiers[m])
    {
        case ACCESS_MODIFIER_UP:
            f->modifiers[m] = ACCESS_MODIFIER_LATCHED;
            pass(f, key, false);
            modifier_sound(f, ACCESS_SOUND_LOW_HIGH);
            break;
        case ACCESS_MODIFIER_LATCHED:
            if(f->settings.sticky_lock)
            {
                f->modifiers[m] = ACCESS_MODIFIER_LOCKED;
                modifier_sound(f, ACCESS_SOUND_HIGH);
                break;
            }

            // Without locking, a second press lets it go.
            f->modifiers[m] = ACCESS_MODIFIER_UP;
            pass(f, key, true);
            modifier_sound(f, ACCESS_SOUND_LOW);
            break;
        case ACCESS_MODIFIER_LOCKED:
            f->modifiers[m] = ACCESS_MODIFIER_UP;
            pass(f, key, true);
            modifier_sound(f, ACCESS_SOUND_LOW);
            break;
    }
}

/** A key that is no modifier pressed while StickyKeys is on: the latched modifiers are let go after it. */
static void sticky_key(access_filter *f, uint8_t key)
{
    pass(f, key, false);

    for(int i = 0; i < ACCESS_MODIFIERS; i++)
    {
        if(f->modifiers[i] == ACCESS_MODIFIER_UP) continue;

        // Held on the keyboard, it is a chord's, and goes up with its own release.
        if(is_down(f, modifier_keys[i]))
        {
            f->used_held[i] = true;
            continue;
        }

        if(f->modifiers[i] == ACCESS_MODIFIER_LATCHED)
        {
            f->modifiers[i] = ACCESS_MODIFIER_UP;
            pass(f, modifier_keys[i], true);
        }
    }
}

void access_event(access_filter *filter, kbd_event event, uint64_t now)
{
    access_filter *f      = filter;
    bool           repeat = !event.released && is_down(f, event.key);
    bool           chord  = !event.released && !repeat && other_down(f, event.key);
    bool           toggle = false;
    int            m      = modifier_index(event.key);

    set_down(f, event.key, !event.released);

    // Num Lock held turns ToggleKeys on and off, once it has been held long enough.
    if(event.key == KEY_NUM_LOCK && !repeat)
    {
        f->num_lock_since = now;
        f->num_lock_held  = false;
    }

    // Shift five times in a row, with no other key between, turns StickyKeys on and off.
    if(!event.released && !repeat)
    {
        if(event.key == KEY_LEFT_SHIFT || event.key == KEY_RIGHT_SHIFT)
            toggle = ++f->shift_presses == SHIFT_TIMES;
        else
            f->shift_presses = 0;

        if(toggle) f->shift_presses = 0;
    }

    if(!f->settings.sticky)
    {
        pass(f, event.key, event.released);

        if(toggle) sticky_switch(f, true);

        return;
    }

    // Two keys pressed at once: someone who does not need StickyKeys is typing.
    if(chord && f->settings.sticky_two_keys_off)
    {
        sticky_switch(f, false);
        pass(f, event.key, event.released);
        return;
    }

    if(!event.released && !repeat && f->settings.sticky_click) sound(f, ACCESS_SOUND_CLICK);

    if(m >= 0)
    {
        // A modifier held down repeats; that is not another press.
        if(!repeat) sticky_modifier(f, m, event.released);
    }
    else if(!event.released && !repeat)
        sticky_key(f, event.key);
    else
        pass(f, event.key, event.released);

    if(toggle) sticky_switch(f, false);
}

void access_tick(access_filter *filter, uint64_t now)
{
    access_filter *f = filter;

    if(is_down(f, KEY_NUM_LOCK) && !f->num_lock_held && now - f->num_lock_since >= NUM_LOCK_HOLD)
    {
        f->num_lock_held   = true;
        f->settings.toggle = !f->settings.toggle;

        if(f->settings.toggle_sound_on_off) sound(f, f->settings.toggle ? ACCESS_SOUND_ON : ACCESS_SOUND_OFF);
    }
}