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
        ACCESS_SOUND_ON,        ///< An up-siren: an aid turned on.
        ACCESS_SOUND_OFF,       ///< A down-siren: an aid turned off.
        ACCESS_SOUND_LOW_HIGH,  ///< A low beep, then a high one: a modifier latched.
        ACCESS_SOUND_HIGH,      ///< A high beep: a modifier locked.
        ACCESS_SOUND_LOW,       ///< A low beep: a modifier let go.
        ACCESS_SOUND_CLICK,     ///< A click: a key pressed.
    } access_sound;

    /** The aids' settings; access_defaults() gives AccessDOS's. */
    typedef struct
    {
        bool sticky;                 ///< StickyKeys is on.
        bool sticky_sound_on_off;    ///< The sirens when Shift five times turns it on or off.
        bool sticky_sound_modifier;  ///< The beeps when a modifier is latched, locked and released.
        bool sticky_click;           ///< A click for every key pressed while StickyKeys is on.
        bool sticky_two_keys_off;    ///< Two keys pressed at once turn StickyKeys off.
        bool sticky_lock;            ///< A modifier pressed twice locks.
        bool toggle;                 ///< ToggleKeys is on.
        bool toggle_sound_on_off;    ///< The sirens when Num Lock held turns it on or off.
    } access_settings;

    /** Passes a key event on, to the layout. */
    typedef void (*access_key_function)(void *context, kbd_event event);

    /** Makes a sound. */
    typedef void (*access_sound_function)(void *context, access_sound sound);

    /** Whether the lock of a lock key, KEY_CAPS_LOCK, KEY_NUM_LOCK or KEY_SCROLL_LOCK, is on. */
    typedef bool (*access_lock_function)(void *context, uint8_t key);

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
        void                 *context;

        uint8_t         down[32];  ///< The keys held on the keyboard, a bit each.
        access_modifier modifiers[ACCESS_MODIFIERS];
        bool            used_held[ACCESS_MODIFIERS];  ///< A modifier held while another key was pressed.
        bool            swallow_release[ACCESS_MODIFIERS];
        unsigned        shift_presses;   ///< Shift pressed in a row, with no other key between.
        uint64_t        num_lock_since;  ///< When Num Lock was pressed, while it is held.
        bool            num_lock_held;   ///< Num Lock has been held long enough; until it is let go.
    } access_filter;

    /** AccessDOS's settings: every aid off, with the sounds and choices it starts with. */
    void access_defaults(access_settings *settings);

    /**
     * Sets up @p filter with the default settings; @p key and @p sound get what it gives out, and @p lock tells it the
     * locks the layout keeps.
     */
    void access_init(access_filter *filter, access_key_function key, access_sound_function sound,
                     access_lock_function lock, void *context);

    /** Changes the settings; a modifier StickyKeys held down is let go when StickyKeys goes off. */
    void access_set(access_filter *filter, const access_settings *settings);

    /** A key event from a keyboard, at @p now milliseconds; a press of a key already down is the keyboard's repeat. */
    void access_event(access_filter *filter, kbd_event event, uint64_t now);

    /** The time passing, @p now milliseconds, for what keys held do: called every few milliseconds. */
    void access_tick(access_filter *filter, uint64_t now);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_KERNEL_CONSOLE_ACCESS_H