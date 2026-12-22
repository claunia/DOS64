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
 * @file access.h
 * @brief The keyboard's access aids, after AccessDOS: filters between the keyboards and the layout.
 *
 * The keys of every keyboard, PS/2 and USB, go through the filters before the layout sees them. A filter may pass a
 * key on, hold it back, change when it is released, or make key events of its own, and it asks for the sounds that
 * tell the user what it did. The filters keep no global state: the kernel has one, and the tests as many as they
 * want.
 */

#ifndef DOS64_KERNEL_CONSOLE_ACCESS_H
#define DOS64_KERNEL_CONSOLE_ACCESS_H

#include <stdbool.h>
#include <stdint.h>

#include <kbd/scancode.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** The sounds the filters make. */
    typedef enum
    {
        ACCESS_SOUND_ON,         ///< An up-siren: an aid turned on.
        ACCESS_SOUND_OFF,        ///< A down-siren: an aid turned off.
        ACCESS_SOUND_LOW_HIGH,   ///< A low beep, then a high one: a modifier latched.
        ACCESS_SOUND_HIGH,       ///< A high beep: a modifier locked.
        ACCESS_SOUND_LOW,        ///< A low beep: a modifier let go.
        ACCESS_SOUND_CLICK,      ///< A click: a key pressed.
        ACCESS_SOUND_WARNING,    ///< Three short beeps: the right Shift has been held for 4 seconds.
        ACCESS_SOUND_ON_TWICE,   ///< Two up-sirens: the Keyboard Response group's first emergency settings.
        ACCESS_SOUND_ON_THRICE,  ///< Three up-sirens: its second emergency settings.
        ACCESS_SOUND_SHORT,      ///< A short beep: SerialKeys could not make out what came.
        ACCESS_SOUND_LONG,       ///< A long beep: SerialKeys went back to 300 baud after errors.
    } access_sound;

    /** What ShowSounds shows for a sound: a note, followed by what kind of sound it was. */
    typedef enum
    {
        ACCESS_SHOWN_NONE,   ///< Nothing: a click.
        ACCESS_SHOWN_UP,     ///< An up-siren.
        ACCESS_SHOWN_DOWN,   ///< A down-siren.
        ACCESS_SHOWN_HIGH,   ///< A high beep.
        ACCESS_SHOWN_LOW,    ///< A low beep.
        ACCESS_SHOWN_OTHER,  ///< A sound of another program's, half a second or longer: the note alone.
    } access_shown;

    /** The aids' settings; access_defaults() gives AccessDOS's, with every aid off. */
    typedef struct
    {
        bool     sticky;                 ///< StickyKeys is on.
        bool     sticky_sound_on_off;    ///< The sirens when Shift five times turns it on or off.
        bool     sticky_sound_modifier;  ///< The beeps when a modifier is latched, locked and released.
        bool     sticky_click;           ///< A click for every key pressed while StickyKeys is on.
        bool     sticky_two_keys_off;    ///< Two keys pressed at once turn StickyKeys off.
        bool     sticky_lock;            ///< A modifier pressed twice locks.
        bool     toggle;                 ///< ToggleKeys is on.
        bool     toggle_sound_on_off;    ///< The sirens when Num Lock held turns it on or off.
        bool     response;               ///< The Keyboard Response group (RepeatKeys, SlowKeys, BounceKeys) is on.
        bool     response_sound;         ///< The sirens when the right Shift held turns it on or off.
        uint32_t repeat_rate;            ///< RepeatKeys: milliseconds between a held key's repeats; 0 for no repeat.
        uint32_t repeat_delay;           ///< RepeatKeys: milliseconds a key is held before it repeats.
        uint32_t slow;                   ///< SlowKeys: milliseconds a key is held before it is taken; 0 for off.
        bool     slow_click;             ///< SlowKeys: a click when a key is pressed, and another when it is taken.
        uint32_t bounce;           ///< BounceKeys: milliseconds after its release a key is not taken again; 0 for off.
        bool     mouse;            ///< MouseKeys is on.
        bool     mouse_sound;      ///< The sirens when left Alt, left Shift and Num Lock turn it on or off.
        uint32_t mouse_speed;      ///< MouseKeys: the pointer's top speed, in pixels a second.
        uint32_t mouse_ramp;       ///< MouseKeys: milliseconds a key is held before the pointer reaches its top speed.
        bool     show_note;        ///< ShowSounds: a symbol in the top left corner for each sound.
        bool     show_flash;       ///< ShowSounds: the screen flashes for each sound instead.
        bool     serial;           ///< SerialKeys takes its port.
        uint8_t  serial_port;      ///< SerialKeys: 1 to 4, for COM1 to COM4.
        uint32_t serial_baud;      ///< SerialKeys: 300, 600, 1200, 2400, 4800 or 9600.
        bool     timeout;          ///< TimeOut turns the aids off once the keyboard and mouse are left alone.
        uint32_t timeout_minutes;  ///< TimeOut: 5, 10, 15 or 30.
        bool     timeout_sound;    ///< TimeOut: a siren when it turns them off.
    } access_settings;

    /** Passes a key event on, to the layout. */
    typedef void (*access_key_function)(void *context, kbd_event event);

    /** Makes a sound. */
    typedef void (*access_sound_function)(void *context, access_sound sound);

    /** Whether the lock of a lock key, KEY_CAPS_LOCK, KEY_NUM_LOCK or KEY_SCROLL_LOCK, is on. */
    typedef bool (*access_lock_function)(void *context, uint8_t key);

#define ACCESS_MOUSE_LEFT  0x01
#define ACCESS_MOUSE_RIGHT 0x02

    /** MouseKeys moves the pointer @p dx pixels right and @p dy down, with ACCESS_MOUSE_* @p buttons down after it. */
    typedef void (*access_mouse_function)(void *context, int32_t dx, int32_t dy, uint8_t buttons);

    /** A modifier's StickyKeys state. */
    typedef enum
    {
        ACCESS_MODIFIER_UP,
        ACCESS_MODIFIER_LATCHED,  ///< Down for the next key only.
        ACCESS_MODIFIER_LOCKED,   ///< Down until pressed again.
    } access_modifier;

#define ACCESS_MODIFIERS 6  ///< Left and right Shift, Ctrl and Alt.

    typedef struct
    {
        access_settings       settings;
        access_key_function   key;
        access_sound_function sound;
        access_lock_function  lock;
        access_mouse_function mouse;
        void                 *context;
        uint64_t              now;  ///< The time of the event or tick being handled.

        uint8_t         down[32];         ///< The keys taken and not let go, a bit each.
        uint8_t         held[32];         ///< The keys held on the keyboard.
        uint8_t         ignored[32];      ///< Presses BounceKeys left out, until their release.
        uint64_t        pressed_at[256];  ///< When each key held was pressed.
        access_modifier modifiers[ACCESS_MODIFIERS];
        bool            used_held[ACCESS_MODIFIERS];  ///< A modifier held while another key was pressed.
        bool            swallow_release[ACCESS_MODIFIERS];
        unsigned        shift_presses;      ///< Shift pressed in a row, with no other key between.
        bool            num_lock_held;      ///< Num Lock has been held long enough; until it is let go.
        unsigned        right_shift_stage;  ///< The steps of the right Shift held done so far, 0 to 4.
        bool            right_shift_on;     ///< Its 8 seconds turned the group on.
        uint8_t         repeat_key;         ///< The key RepeatKeys repeats, or 0.
        uint64_t        repeat_at;          ///< When it repeats next.
        uint8_t         last_released;      ///< The last key let go, for BounceKeys.
        uint64_t        released_at;
        bool            mouse_pad;       ///< The keypad is MouseKeys's; Num Lock gives it back while MouseKeys is on.
        uint8_t         mouse_active;    ///< The buttons 5, + and 0 press: ACCESS_MOUSE_*.
        uint8_t         mouse_locked;    ///< The buttons 0 holds down, until the period.
        uint8_t         mouse_clicking;  ///< The buttons 5 holds down while it is held.
        uint8_t         mouse_double;    ///< The buttons + holds down at this step of its double click.
        unsigned        double_step;     ///< The steps of +'s double click left.
        uint64_t        double_at;       ///< When the next one comes.
        uint8_t         move_key;        ///< The keypad key moving the pointer, or 0.
        uint64_t        move_since;      ///< When it was pressed.
        int64_t         moved;           ///< Pixels it has moved the pointer.
        uint64_t        last_used;       ///< When a key was last pressed or let go, or a mouse moved, for TimeOut.
    } access_filter;

    /** AccessDOS's settings: every aid off, with the sounds and choices it starts with. */
    void access_defaults(access_settings *settings);

    /** What ShowSounds shows for an aid's sound. */
    access_shown access_sound_shown(access_sound sound);

    /** The two characters ShowSounds shows for @p shown, in code page 437 (the note, and its sign or a blank). */
    void access_shown_glyphs(access_shown shown, uint8_t glyphs[2]);

    /**
     * Sets up @p filter with the default settings; @p key, @p sound and @p mouse get what it gives out, and @p lock
     * tells it the locks the layout keeps.
     */
    void access_init(access_filter *filter, access_key_function key, access_sound_function sound,
                     access_lock_function lock, access_mouse_function mouse, void *context);

    /** Changes the settings; a modifier StickyKeys held down is let go when StickyKeys goes off. */
    void access_set(access_filter *filter, const access_settings *settings);

    /**
     * A key event from a keyboard, at @p now milliseconds; a press of a key already held is the keyboard's repeat,
     * which RepeatKeys replaces with its own when the Keyboard Response group is on.
     */
    void access_event(access_filter *filter, kbd_event event, uint64_t now);

    /** The time passing, @p now milliseconds, for what keys held do: called every few milliseconds. */
    void access_tick(access_filter *filter, uint64_t now);

    /** A mouse was used, at @p now, for TimeOut: the keys tell it themselves. */
    void access_activity(access_filter *filter, uint64_t now);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_KERNEL_CONSOLE_ACCESS_H