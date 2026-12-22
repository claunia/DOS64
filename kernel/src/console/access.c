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
 * @brief The keyboard's access aids, after AccessDOS: StickyKeys, ToggleKeys, the Keyboard Response group and
 *        MouseKeys.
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
 *
 * The Keyboard Response group, on and off together, works on the keys as they are pressed on the keyboard, before
 * the others: SlowKeys takes a key only once it has been held for the acceptance delay, BounceKeys leaves out a key
 * pressed again too soon after its release, and RepeatKeys repeats a key held at its own delay and rate, or not at
 * all, in place of the keyboard's repeats. The right Shift held turns the group on and off: three short beeps at 4
 * seconds, as a warning, then at 8 the group goes on or off; if it went on, at 12 seconds its first emergency
 * settings take over (no repeat, no SlowKeys, BounceKeys at 1 second) and at 16 its second (no repeat, SlowKeys at 2
 * seconds), for someone who cannot use the keyboard otherwise.
 *
 * MouseKeys makes the numeric keypad a mouse. Left Alt, left Shift and Num Lock pressed together, or with StickyKeys
 * one after the other, turn it on and off; while it is on, Num Lock gives the keypad back, as a numeric or cursor pad,
 * and takes it again. 1 to 4 and 6 to 9 move the pointer that way: a pixel at once, then faster and faster, to the top
 * speed after the time set. / makes the left button the one the others press, * both, - the right; 5 presses it while
 * it is held, + clicks it twice, 0 holds it down and the period lets it go.
 *
 * TimeOut turns StickyKeys, MouseKeys, ToggleKeys and the Keyboard Response group off once no key has been pressed and
 * no mouse used for the time set, so that the next one at the computer finds it as usual; ShowSounds and SerialKeys,
 * which are set up rather than turned on, stay.
 */

#include "console/access.h"

static const uint8_t modifier_keys[ACCESS_MODIFIERS] = {KEY_LEFT_SHIFT, KEY_RIGHT_SHIFT, KEY_LEFT_CTRL,
                                                        KEY_RIGHT_CTRL, KEY_LEFT_ALT,    KEY_RIGHT_ALT};

#define SHIFT_TIMES   5     ///< Shift pressed this many times in a row turns StickyKeys on and off.
#define KEYPAD_STAR   0x37  ///< The keypad's *, which kbd/scancode.h has no name for.
#define DOUBLE_STEP   60    ///< Milliseconds between the presses and releases of +'s double click.
#define NUM_LOCK_HOLD 5000  ///< Milliseconds Num Lock is held to turn ToggleKeys on and off.

// The right Shift held: the warning, the group on or off, and its two emergency settings, in milliseconds.
#define RIGHT_SHIFT_WARNING 4000
#define RIGHT_SHIFT_SWITCH  8000
#define RIGHT_SHIFT_FIRST   12000
#define RIGHT_SHIFT_SECOND  16000

void access_defaults(access_settings *settings)
{
    *settings = (access_settings){.sticky                = false,
                                  .sticky_sound_on_off   = true,
                                  .sticky_sound_modifier = true,
                                  .sticky_click          = false,
                                  .sticky_two_keys_off   = true,
                                  .sticky_lock           = true,
                                  .toggle                = false,
                                  .toggle_sound_on_off   = true,
                                  .response              = false,
                                  .response_sound        = true,
                                  .repeat_rate           = 1000,
                                  .repeat_delay          = 1000,
                                  .slow                  = 1000,
                                  .slow_click            = true,
                                  .bounce                = 0,
                                  .mouse                 = false,
                                  .mouse_sound           = true,
                                  .mouse_speed           = 80,
                                  .mouse_ramp            = 1000,
                                  .show_note             = false,
                                  .show_flash            = false,
                                  .serial                = false,
                                  .serial_port           = 1,
                                  .serial_baud           = 300,
                                  .timeout               = false,
                                  .timeout_minutes       = 10,
                                  .timeout_sound         = true};
}

access_shown access_sound_shown(access_sound sound)
{
    switch(sound)
    {
        case ACCESS_SOUND_ON:
        case ACCESS_SOUND_ON_TWICE:
        case ACCESS_SOUND_ON_THRICE:
            return ACCESS_SHOWN_UP;
        case ACCESS_SOUND_OFF:
            return ACCESS_SHOWN_DOWN;
        case ACCESS_SOUND_HIGH:
        case ACCESS_SOUND_LOW_HIGH:  // It ends high.
        case ACCESS_SOUND_WARNING:
        case ACCESS_SOUND_SHORT:
        case ACCESS_SOUND_LONG:
            return ACCESS_SHOWN_HIGH;
        case ACCESS_SOUND_LOW:
            return ACCESS_SHOWN_LOW;
        default:
            return ACCESS_SHOWN_NONE;  // Clicks are not shown, as AccessDOS did not show them.
    }
}

void access_shown_glyphs(access_shown shown, uint8_t glyphs[2])
{
    // The note (0Eh), then an arrow up (18h) or down (19h), a solid dot (07h) or a hollow one (09h).
    static const uint8_t signs[] = {' ', 0x18, 0x19, 0x07, 0x09, ' '};

    glyphs[0] = shown == ACCESS_SHOWN_NONE ? ' ' : 0x0E;
    glyphs[1] = signs[shown];
}

void access_init(access_filter *filter, access_key_function key, access_sound_function sound, access_lock_function lock,
                 access_mouse_function mouse, void *context)
{
    *filter = (access_filter){.key          = key,
                              .sound        = sound,
                              .lock         = lock,
                              .mouse        = mouse,
                              .context      = context,
                              .mouse_pad    = true,
                              .mouse_active = ACCESS_MOUSE_LEFT};
    access_defaults(&filter->settings);
}

static int modifier_index(uint8_t key)
{
    for(int i = 0; i < ACCESS_MODIFIERS; i++)
        if(modifier_keys[i] == key) return i;

    return -1;
}

static bool bit(const uint8_t *bits, uint8_t key) { return bits[key >> 3] & (1u << (key & 7)); }

static void set_bit(uint8_t *bits, uint8_t key, bool on)
{
    if(on)
        bits[key >> 3] |= (uint8_t)(1u << (key & 7));
    else
        bits[key >> 3] &= (uint8_t)~(1u << (key & 7));
}

static bool is_down(const access_filter *f, uint8_t key) { return bit(f->down, key); }

static void set_down(access_filter *f, uint8_t key, bool down) { set_bit(f->down, key, down); }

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

static void mouse_stop(access_filter *f);

void access_set(access_filter *filter, const access_settings *settings)
{
    if(filter->settings.sticky && !settings->sticky) drop_modifiers(filter);
    if(filter->settings.mouse && !settings->mouse) mouse_stop(filter);
    if(!filter->settings.mouse && settings->mouse) filter->mouse_pad = true;

    // TimeOut counts from when it is turned on.
    if(!filter->settings.timeout && settings->timeout) filter->last_used = filter->now;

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

/** The latched modifiers are let go, after the key they were for; those held on the keyboard go with their release. */
static void release_latched(access_filter *f)
{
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

/** A key that is no modifier pressed while StickyKeys is on: the latched modifiers are let go after it. */
static void sticky_key(access_filter *f, uint8_t key)
{
    pass(f, key, false);
    release_latched(f);
}

// ----- MouseKeys

/** The buttons MouseKeys has down. */
static uint8_t mouse_buttons(const access_filter *f)
{ return (uint8_t)(f->mouse_locked | f->mouse_clicking | f->mouse_double); }

static void mouse_report(access_filter *f, int32_t dx, int32_t dy)
{
    if(f->mouse) f->mouse(f->context, dx, dy, mouse_buttons(f));
}

/** MouseKeys stops: the pointer and the buttons it holds are let go. */
static void mouse_stop(access_filter *f)
{
    bool held = mouse_buttons(f);

    f->mouse_locked = f->mouse_clicking = f->mouse_double = 0;
    f->double_step                                        = 0;
    f->move_key                                           = 0;

    if(held) mouse_report(f, 0, 0);
}

static void mouse_switch(access_filter *f, bool on)
{
    if(!on) mouse_stop(f);

    f->settings.mouse = on;
    f->mouse_pad      = true;

    // A mouse that moves nothing yet, so that it is there to move.
    if(on) mouse_report(f, 0, 0);

    if(f->settings.mouse_sound) sound(f, on ? ACCESS_SOUND_ON : ACCESS_SOUND_OFF);
}

/** The keypad key's direction, or false for one that does not move the pointer. */
static bool direction(uint8_t key, int32_t *dx, int32_t *dy)
{
    switch(key)
    {
        case KEY_KEYPAD_7:
            *dx = -1;
            *dy = -1;
            return true;
        case KEY_KEYPAD_8:
            *dx = 0;
            *dy = -1;
            return true;
        case KEY_KEYPAD_9:
            *dx = 1;
            *dy = -1;
            return true;
        case KEY_KEYPAD_4:
            *dx = -1;
            *dy = 0;
            return true;
        case KEY_KEYPAD_6:
            *dx = 1;
            *dy = 0;
            return true;
        case KEY_KEYPAD_1:
            *dx = -1;
            *dy = 1;
            return true;
        case KEY_KEYPAD_2:
            *dx = 0;
            *dy = 1;
            return true;
        case KEY_KEYPAD_3:
            *dx = 1;
            *dy = 1;
            return true;
        default:
            return false;
    }
}

static bool is_mouse_key(uint8_t key)
{
    int32_t dx, dy;

    return direction(key, &dx, &dy) || key == KEY_KEYPAD_5 || key == KEY_KEYPAD_0 || key == KEY_KEYPAD_PERIOD ||
           key == KEY_KEYPAD_PLUS || key == KEY_KEYPAD_MINUS || key == KEYPAD_STAR || key == KEY_KEYPAD_SLASH;
}

/** A keypad key MouseKeys takes: pressed (not the keyboard's repeats) or let go. */
static void mouse_key(access_filter *f, uint8_t key, bool released, bool repeat)
{
    int32_t dx, dy;

    if(repeat) return;

    if(direction(key, &dx, &dy))
    {
        if(released)
        {
            if(f->move_key == key) f->move_key = 0;

            return;
        }

        // A pixel at once, so that a tap moves it by one; holding it, the tick does the rest.
        f->move_key   = key;
        f->move_since = f->now;
        f->moved      = 1;
        mouse_report(f, dx, dy);
        return;
    }

    if(key == KEY_KEYPAD_5)
    {
        f->mouse_clicking = released ? 0 : f->mouse_active;
        mouse_report(f, 0, 0);
        return;
    }

    if(released) return;

    switch(key)
    {
        case KEY_KEYPAD_SLASH:
            f->mouse_active = ACCESS_MOUSE_LEFT;
            break;
        case KEYPAD_STAR:
            f->mouse_active = ACCESS_MOUSE_LEFT | ACCESS_MOUSE_RIGHT;
            break;
        case KEY_KEYPAD_MINUS:
            f->mouse_active = ACCESS_MOUSE_RIGHT;
            break;
        case KEY_KEYPAD_0:
            f->mouse_locked |= f->mouse_active;
            mouse_report(f, 0, 0);
            break;
        case KEY_KEYPAD_PERIOD:
            f->mouse_locked = 0;
            mouse_report(f, 0, 0);
            break;
        case KEY_KEYPAD_PLUS:
            // Down, up, down, up: the first step now, the others from the tick.
            f->mouse_double = f->mouse_active;
            f->double_step  = 3;
            f->double_at    = f->now + DOUBLE_STEP;
            mouse_report(f, 0, 0);
            break;
    }
}

/** Whether left Alt or left Shift is down, held or latched by StickyKeys. */
static bool modifier_down(const access_filter *f, uint8_t key)
{
    int m = modifier_index(key);

    return is_down(f, key) || (m >= 0 && f->modifiers[m] != ACCESS_MODIFIER_UP);
}

/** MouseKeys's part of a key taken; true when it was MouseKeys's. */
static bool mouse_event(access_filter *f, kbd_event event, bool repeat)
{
    // Left Alt, left Shift and Num Lock turn it on and off; latched modifiers were for this key.
    if(event.key == KEY_NUM_LOCK && !event.released && !repeat && modifier_down(f, KEY_LEFT_ALT) &&
       modifier_down(f, KEY_LEFT_SHIFT))
    {
        mouse_switch(f, !f->settings.mouse);
        release_latched(f);
        return true;
    }

    if(!f->settings.mouse) return false;

    // Num Lock switches the keypad between MouseKeys and what it was, its lock left as it is.
    if(event.key == KEY_NUM_LOCK)
    {
        if(!event.released && !repeat)
        {
            f->mouse_pad = !f->mouse_pad;

            if(!f->mouse_pad) mouse_stop(f);
        }

        return true;
    }

    if(!f->mouse_pad || !is_mouse_key(event.key)) return false;

    mouse_key(f, event.key, event.released, repeat);
    return true;
}

/** MouseKeys's time: the pointer moves on, faster and faster, and +'s double click goes on. */
static void mouse_tick(access_filter *f)
{
    if(f->double_step && f->now >= f->double_at)
    {
        f->double_step--;
        f->mouse_double = f->double_step & 1 ? f->mouse_active : 0;  // Up, down, up.
        f->double_at    = f->now + DOUBLE_STEP;
        mouse_report(f, 0, 0);
    }

    int32_t dx, dy;

    if(!f->move_key || !is_down(f, f->move_key) || !direction(f->move_key, &dx, &dy)) return;

    // The distance grows with the square of the time until the top speed, then evenly: in thousandths of a pixel.
    int64_t t     = (int64_t)(f->now - f->move_since);
    int64_t ramp  = f->settings.mouse_ramp ? f->settings.mouse_ramp : 1;
    int64_t speed = f->settings.mouse_speed;
    int64_t far   = t < ramp ? speed * t * t / (2 * ramp) : speed * ramp / 2 + speed * (t - ramp);
    int64_t step  = 1 + far / 1000 - f->moved;

    if(step <= 0) return;

    f->moved += step;
    mouse_report(f, (int32_t)(dx * step), (int32_t)(dy * step));
}

/** A key event taken: the Keyboard Response group let it through, or made it; StickyKeys and ToggleKeys see it. */
static void take_event(access_filter *f, kbd_event event)
{
    bool repeat = !event.released && is_down(f, event.key);
    bool chord  = !event.released && !repeat && other_down(f, event.key);
    bool toggle = false;
    int  m      = modifier_index(event.key);

    set_down(f, event.key, !event.released);

    if(mouse_event(f, event, repeat)) return;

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

/** Keys RepeatKeys repeats: not the modifiers, the lock keys, Pause and Break, which the keyboard does not repeat. */
static bool repeats(uint8_t key)
{ return modifier_index(key) < 0 && !is_lock_key(key) && key != KEY_PAUSE && key != KEY_BREAK; }

/** The Keyboard Response group takes a key pressed: it goes on, and RepeatKeys starts waiting to repeat it. */
static void take(access_filter *f, uint8_t key, uint64_t now)
{
    take_event(f, (kbd_event){.key = key});

    if(f->settings.repeat_rate && repeats(key))
    {
        f->repeat_key = key;
        f->repeat_at  = now + f->settings.repeat_delay;
    }
}

void access_event(access_filter *filter, kbd_event event, uint64_t now)
{
    access_filter *f   = filter;
    uint8_t        key = event.key;

    f->now       = now;
    f->last_used = now;

    if(!event.released)
    {
        // The keyboard's repeat: RepeatKeys makes its own instead.
        if(bit(f->held, key))
        {
            if(!f->settings.response) take_event(f, event);

            return;
        }

        set_bit(f->held, key, true);
        f->pressed_at[key] = now;

        if(key == KEY_NUM_LOCK) f->num_lock_held = false;
        if(key == KEY_RIGHT_SHIFT) f->right_shift_stage = 0;

        if(!f->settings.response)
        {
            take_event(f, event);
            return;
        }

        // SlowKeys takes the key from the tick, once it has been held long enough.
        if(f->settings.slow)
        {
            if(f->settings.slow_click) sound(f, ACCESS_SOUND_CLICK);

            return;
        }

        if(f->settings.bounce && key == f->last_released && now - f->released_at < f->settings.bounce)
        {
            set_bit(f->ignored, key, true);
            return;
        }

        take(f, key, now);
        return;
    }

    set_bit(f->held, key, false);

    // A press left out, or one SlowKeys never took, has no release.
    if(bit(f->ignored, key))
    {
        set_bit(f->ignored, key, false);
        return;
    }

    if(f->settings.response && !is_down(f, key)) return;

    if(f->repeat_key == key) f->repeat_key = 0;

    f->last_released = key;
    f->released_at   = now;
    take_event(f, event);
}

/** The right Shift held: the warning, the group on or off, then its emergency settings, each once. */
static void right_shift_held(access_filter *f, uint64_t held)
{
    access_settings *s = &f->settings;

    if(f->right_shift_stage == 0 && held >= RIGHT_SHIFT_WARNING)
    {
        f->right_shift_stage = 1;
        sound(f, ACCESS_SOUND_WARNING);
    }
    else if(f->right_shift_stage == 1 && held >= RIGHT_SHIFT_SWITCH)
    {
        f->right_shift_stage = 2;
        s->response          = !s->response;
        f->right_shift_on    = s->response;
        f->repeat_key        = 0;

        if(s->response_sound) sound(f, s->response ? ACCESS_SOUND_ON : ACCESS_SOUND_OFF);
    }
    else if(f->right_shift_stage == 2 && f->right_shift_on && held >= RIGHT_SHIFT_FIRST)
    {
        f->right_shift_stage = 3;
        s->repeat_rate       = 0;
        s->slow              = 0;
        s->bounce            = 1000;
        sound(f, ACCESS_SOUND_ON_TWICE);
    }
    else if(f->right_shift_stage == 3 && held >= RIGHT_SHIFT_SECOND)
    {
        f->right_shift_stage = 4;
        s->repeat_rate       = 0;
        s->slow              = 2000;
        s->bounce            = 0;
        sound(f, ACCESS_SOUND_ON_THRICE);
    }
}

void access_activity(access_filter *filter, uint64_t now) { filter->last_used = now; }

/** TimeOut: the aids someone turned on and left go off, so that the next one at the computer finds it as usual. */
static void time_out(access_filter *f)
{
    access_settings *s = &f->settings;

    if(!s->sticky && !s->mouse && !s->toggle && !s->response) return;

    if(s->sticky) drop_modifiers(f);
    if(s->mouse) mouse_stop(f);

    s->sticky = s->mouse = s->toggle = s->response = false;
    f->repeat_key                                  = 0;

    if(s->timeout_sound) sound(f, ACCESS_SOUND_OFF);
}

void access_tick(access_filter *filter, uint64_t now)
{
    access_filter *f = filter;

    f->now = now;

    if(f->settings.timeout && now - f->last_used >= (uint64_t)f->settings.timeout_minutes * 60000)
    {
        time_out(f);
        f->last_used = now;
    }

    if(f->settings.mouse) mouse_tick(f);

    if(bit(f->held, KEY_NUM_LOCK) && !f->num_lock_held && now - f->pressed_at[KEY_NUM_LOCK] >= NUM_LOCK_HOLD)
    {
        f->num_lock_held   = true;
        f->settings.toggle = !f->settings.toggle;

        if(f->settings.toggle_sound_on_off) sound(f, f->settings.toggle ? ACCESS_SOUND_ON : ACCESS_SOUND_OFF);
    }

    if(bit(f->held, KEY_RIGHT_SHIFT)) right_shift_held(f, now - f->pressed_at[KEY_RIGHT_SHIFT]);

    if(!f->settings.response) return;

    // SlowKeys: the keys held long enough are taken, with a click.
    if(f->settings.slow)
        for(unsigned i = 0; i < sizeof(f->held); i++)
        {
            if(!f->held[i]) continue;

            for(unsigned b = 0; b < 8; b++)
            {
                uint8_t key = (uint8_t)(i * 8 + b);

                if(!bit(f->held, key) || is_down(f, key) || bit(f->ignored, key)) continue;
                if(now - f->pressed_at[key] < f->settings.slow) continue;

                if(f->settings.slow_click) sound(f, ACCESS_SOUND_CLICK);

                take(f, key, now);
            }
        }

    // RepeatKeys: the key held repeats.
    if(f->repeat_key && f->settings.repeat_rate && is_down(f, f->repeat_key) && now >= f->repeat_at)
    {
        take_event(f, (kbd_event){.key = f->repeat_key});
        f->repeat_at = now + f->settings.repeat_rate;
    }
}