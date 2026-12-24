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
 * @file keyboard.h
 * @brief The keyboard as DOS sees it: shift state, layout and BIOS key codes.
 */

#ifndef DOS64_KERNEL_CONSOLE_KEYBOARD_H
#define DOS64_KERNEL_CONSOLE_KEYBOARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <dos64/syscalls.h>

#include <kbd/layout.h>
#include <kbd/scancode.h>

#include "console/access.h"

/** Starts the keyboard with the US layout and Num Lock on. Returns false when there is no keyboard. */
bool keyboard_init(void);

/**
 * A key from a keyboard other than the PS/2 one (USB HID), in interrupt context or with interrupts off: it goes
 * through the layout, the locks and the type-ahead buffer as the PS/2 keyboard's keys do. Repeats are the caller's.
 */
void keyboard_key(kbd_event event);

/**
 * The keyboard's mode, a DOS64_KEYBOARD_MODE_*. In raw mode (decision D089) keys stop going through the layout to the
 * type-ahead buffer, and their presses and releases go to a queue keyboard_raw_read() empties instead, for a program
 * that emulates a keyboard; the shift and lock state still follow the keys. In key event mode (D252) keys go through
 * the layout as ever, and each press and release goes with the key words it gave to a queue keyboard_keys_read()
 * empties, for games and graphical programs. Ctrl+Alt+Del restarts the computer in every mode. Changing the mode
 * empties the queues.
 */
void keyboard_set_mode(int mode);

/** The keyboard's mode. */
int keyboard_mode(void);

/** Takes up to @p count key events of key event mode, the oldest first; returns how many. */
size_t keyboard_keys_read(dos64_key_event *events, size_t count);

/** Whether a key event waits. */
bool keyboard_keys_waiting(void);

/**
 * Secure mode, while LOCK locks the computer (D240): Ctrl+Alt+Del does not restart it, Ctrl+Break is not a break, and
 * the keys go to the program reading them without passing through resident programs' keyboard and Ctrl-C hooks.
 */
void keyboard_set_secure(bool on);

/** Whether the keyboard is in secure mode. */
bool keyboard_secure(void);

/** Takes up to @p count key events from the raw queue, each a key code | DOS64_KEYBOARD_RELEASED; returns how many. */
size_t keyboard_raw_read(uint16_t *events, size_t count);

/** Shows the lock keys' LEDs (bit 0 Scroll, 1 Num, 2 Caps); called in interrupt context. */
typedef void (*keyboard_leds_function)(uint8_t leds);

/** Adds a keyboard whose LEDs follow the lock keys, and shows them on it at once. */
bool keyboard_add_leds(keyboard_leds_function function);

/** Removes it. */
void keyboard_remove_leds(keyboard_leds_function function);

/** The shift state, as the KBD_ flags in kbd/layout.h. */
uint32_t keyboard_shift_flags(void);

/** A mouse was used, which TimeOut counts as the keys are. */
void keyboard_mouse_used(void);

/** Sets the access aids, as DOS64_SYS_ACCESS_SET does; the values must be in their ranges. */
void keyboard_access_set(const access_settings *settings);

/** The access aids' settings now (console/access.h), for ShowSounds. */
const access_settings *keyboard_access_settings(void);

/** Sets Scroll Lock, Num Lock and Caps Lock (KBD_SCROLL_LOCK, KBD_NUM_LOCK, KBD_CAPS_LOCK) and their LEDs. */
void keyboard_set_locks(uint32_t locks);

/** Switches the layout of the typing keys. */
void keyboard_set_layout(const kbd_layout *layout);

/** Tells the keyboard the active code page changed, so that an installed layout gives that code page's characters. */
void keyboard_set_codepage(uint16_t codepage);

/**
 * Installs a layout record of KEYBOARD.SYS, which is copied, or with NULL goes back to the US layout only. Returns
 * false when the record is damaged or there is no memory.
 */
bool keyboard_install(const void *record, size_t size);

/** Uses the installed layout (true) or the US one (false), as Ctrl+Alt+F2 and Ctrl+Alt+F1 do. */
void keyboard_select(bool installed_layout);

/** Chooses the alphabet of a layout with two: 0 or 1. */
void keyboard_set_layer(unsigned layer);

/** Describes the keyboard layout for DOS64_SYS_KEYB_INFO. */
void keyboard_info(dos64_keyb_info *info);

/**
 * Sets the key repeat like MODE CON RATE= DELAY=: @p rate from 1 (2 a second) to 32 (30 a second), @p delay from
 * 1 (0.25 s) to 4 (1 s). Returns false when either is out of range.
 */
bool keyboard_set_typematic(uint32_t rate, uint32_t delay);

/** The key repeat last set, as keyboard_set_typematic() takes it. */
void keyboard_get_typematic(uint32_t *rate, uint32_t *delay);

/** Takes the next key word from the type-ahead buffer, like INT 16h AH=10h without waiting. */
bool keyboard_read(uint16_t *word);

/** Looks at the next key word without taking it, like INT 16h AH=11h. */
bool keyboard_peek(uint16_t *word);

/** Empties the type-ahead buffer. */
void keyboard_flush(void);

/**
 * Puts a key word at the end of the type-ahead buffer as if it had been typed, like INT 16h AH=05h and 4DOS
 * KEYSTACK. Returns false when the buffer is full.
 */
bool keyboard_stuff(uint16_t word);

/**
 * Puts a key word in the type-ahead buffer before the keys the filter has not seen yet, and after the one it is
 * deciding about, as an input method gives the characters it made of the keys it swallowed (decision D060). The word
 * does not go through the filter. Returns false when the buffer is full.
 */
bool keyboard_insert(uint16_t word);

/**
 * The shift state, its low byte as the BIOS keeps it, with which the key the filter is deciding about was typed; the
 * current one outside the filter.
 */
uint8_t keyboard_key_shifts(void);

/** Decides about a new key word before programs see it: true swallows it. */
typedef bool (*keyboard_filter_function)(uint16_t word);

/** Installs the filter new keys go through, for TSR keyboard hooks. */
void keyboard_set_filter(keyboard_filter_function function);

/** Puts the keys that arrived since the last call through the filter; reading and peeking do it first. */
void keyboard_filter_new(void);

/** Called, from deferred work, when Ctrl+Break is pressed. */
typedef void (*keyboard_break_handler)(void);

void keyboard_on_break(keyboard_break_handler handler);

/**
 * Whether Ctrl+Break was pressed since keyboard_take_break_key() last cleared it. Set as the key comes, from the
 * interrupt, so that a debugger stops a program that never makes a system call (D380).
 */
bool keyboard_break_key_pending(void);

/** Clears what keyboard_break_key_pending() says, and gives it. Safe from interrupt handlers. */
bool keyboard_take_break_key(void);

#endif  // DOS64_KERNEL_CONSOLE_KEYBOARD_H