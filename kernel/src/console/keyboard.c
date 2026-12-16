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
 * @file keyboard.c
 * @brief The keyboard as DOS sees it: shift state, layout and BIOS key codes.
 *
 * Key events arrive from the PS/2 driver in its interrupt. Modifiers and lock keys change the shift state, holding
 * Alt while typing a number on the keypad enters that character code, Ctrl+Alt+Del restarts the machine as on DOS,
 * Ctrl+Break and Pause are reported, and every other key is translated to a BIOS key word.
 */

#include "console/keyboard.h"
#include "arch/cpu.h"
#include "core/log.h"
#include "core/power.h"
#include "core/work.h"
#include "dev/ps2kbd.h"

#define DEFAULT_RATE  20  ///< MODE CON RATE=20: about 10 characters a second.
#define DEFAULT_DELAY 2   ///< MODE CON DELAY=2: half a second.

static const kbd_layout      *layout   = &kbd_layout_us;
static uint16_t               codepage = 437;  ///< The active code page, which layouts give characters in.
static volatile uint32_t      flags;
static keyboard_break_handler break_handler;
static uint32_t               alt_number;  ///< Character code typed on the keypad while Alt is held.
static bool                   alt_number_active;

#define BUFFER_SIZE 64  ///< Key words the type-ahead buffer holds; the PC BIOS held 15.

static uint16_t          buffer[BUFFER_SIZE];
static volatile uint32_t buffer_head;  ///< Next word to read.
static volatile uint32_t buffer_tail;  ///< Next free slot.

/** Adds a key word to the type-ahead buffer; a key typed into a full buffer is lost, as on the PC. */
static bool push(uint16_t word)
{
    uint64_t saved = cpu_save_flags_and_disable();
    bool     room  = buffer_tail - buffer_head < BUFFER_SIZE;

    if(room) buffer[buffer_tail++ % BUFFER_SIZE] = word;

    cpu_restore_flags(saved);

    return room;
}

static void deliver(uint16_t word) { push(word); }

static void update_leds(void)
{
    uint8_t leds = (flags & KBD_SCROLL_LOCK ? 1 : 0) | (flags & KBD_NUM_LOCK ? 2 : 0) | (flags & KBD_CAPS_LOCK ? 4 : 0);

    ps2kbd_set_leds(leds);
}

static void reboot_work(void *argument)
{
    (void)argument;
    power_reboot();
}

static void break_work(void *argument)
{
    (void)argument;

    if(break_handler) break_handler();
}

/** Keeps the combined Ctrl and Alt bits in step with the left and right keys. */
static void update_combined(void)
{
    uint32_t f = flags & ~(KBD_CTRL | KBD_ALT);

    if(f & (KBD_LEFT_CTRL_DOWN | KBD_RIGHT_CTRL_DOWN)) f |= KBD_CTRL;
    if(f & (KBD_LEFT_ALT_DOWN | KBD_RIGHT_ALT_DOWN)) f |= KBD_ALT;

    flags = f;
}

/** Handles modifier keys. Returns true when @p event was one. */
static bool modifier(kbd_event event)
{
    uint32_t bit;

    switch(event.key)
    {
        case KEY_LEFT_SHIFT:
            bit = KBD_LEFT_SHIFT;
            break;
        case KEY_RIGHT_SHIFT:
            bit = KBD_RIGHT_SHIFT;
            break;
        case KEY_LEFT_CTRL:
            bit = KBD_LEFT_CTRL_DOWN;
            break;
        case KEY_RIGHT_CTRL:
            bit = KBD_RIGHT_CTRL_DOWN;
            break;
        case KEY_LEFT_ALT:
            bit = KBD_LEFT_ALT_DOWN;
            break;
        case KEY_RIGHT_ALT:
            bit = KBD_RIGHT_ALT_DOWN;
            break;
        default:
            return false;
    }

    flags = event.released ? flags & ~bit : flags | bit;
    update_combined();

    // Releasing Alt after typing a number on the keypad enters that character.
    if(event.released && !(flags & KBD_ALT) && alt_number_active)
    {
        deliver((uint16_t)(alt_number & 0xFF));
        alt_number_active = false;
        alt_number        = 0;
    }

    return true;
}

/** Handles the lock keys, which toggle on press but not on repeat. Returns true when @p event was one. */
static bool lock(kbd_event event)
{
    uint32_t lock_bit, down_bit;

    switch(event.key)
    {
        case KEY_CAPS_LOCK:
            lock_bit = KBD_CAPS_LOCK;
            down_bit = KBD_CAPS_LOCK_DOWN;
            break;
        case KEY_NUM_LOCK:
            lock_bit = KBD_NUM_LOCK;
            down_bit = KBD_NUM_LOCK_DOWN;
            break;
        case KEY_SCROLL_LOCK:
            lock_bit = KBD_SCROLL_LOCK;
            down_bit = KBD_SCROLL_LOCK_DOWN;
            break;
        default:
            return false;
    }

    if(event.released)
        flags &= ~down_bit;
    else if(!(flags & down_bit))
    {
        flags ^= lock_bit;
        flags |= down_bit;
        update_leds();
    }

    return true;
}

/** Digit of a keypad key, or -1. */
static int keypad_digit(uint8_t key)
{
    static const int8_t digits[] = {7, 8, 9, -1, 4, 5, 6, -1, 1, 2, 3, 0};

    return key >= KEY_KEYPAD_7 && key <= KEY_KEYPAD_0 ? digits[key - KEY_KEYPAD_7] : -1;
}

static void on_key(kbd_event event)
{
    if(modifier(event) || lock(event)) return;

    if(event.released)
    {
        if(event.key == KEY_INSERT || event.key == KEY_KEYPAD_0) flags &= ~KBD_INSERT_DOWN;

        return;
    }

    // Any key ends a pause, and is not otherwise used.
    if(flags & KBD_PAUSED)
    {
        flags &= ~KBD_PAUSED;
        return;
    }

    if(event.key == KEY_DELETE || event.key == KEY_KEYPAD_PERIOD)
        if((flags & KBD_CTRL) && (flags & KBD_ALT))
        {
            work_defer(reboot_work, NULL);
            return;
        }

    if(event.key == KEY_BREAK || (event.key == KEY_PAUSE && (flags & KBD_CTRL)))
    {
        // Like the BIOS: whatever was typed ahead is discarded and a zero key word is stored.
        buffer_head = buffer_tail;
        deliver(0x0000);
        work_defer(break_work, NULL);
        return;
    }

    if(event.key == KEY_PAUSE)
    {
        flags |= KBD_PAUSED;
        return;
    }

    int digit = keypad_digit(event.key);

    if((flags & KBD_ALT) && !(flags & KBD_CTRL) && digit >= 0)
    {
        alt_number        = (alt_number * 10 + (uint32_t)digit) % 1000;
        alt_number_active = true;
        return;
    }

    // Insert toggles insert mode on its first press, whether or not Num Lock makes keypad 0 a digit.
    bool insert =
        event.key == KEY_INSERT || (event.key == KEY_KEYPAD_0 && !(flags & KBD_NUM_LOCK) == !(flags & KBD_SHIFT));

    if(insert && !(flags & KBD_INSERT_DOWN)) flags ^= KBD_INSERT;
    if(insert) flags |= KBD_INSERT_DOWN;

    uint16_t word = kbd_translate(layout, event.key, flags);

    if(word) deliver(word);
}

bool keyboard_init(void)
{
    flags = KBD_NUM_LOCK;

    if(!ps2kbd_init(on_key)) return false;

    update_leds();
    keyboard_set_typematic(DEFAULT_RATE, DEFAULT_DELAY);

    return true;
}

uint32_t keyboard_shift_flags(void) { return flags; }

void keyboard_set_locks(uint32_t locks)
{
    uint32_t mask = KBD_SCROLL_LOCK | KBD_NUM_LOCK | KBD_CAPS_LOCK;

    flags = (flags & ~mask) | (locks & mask);
    update_leds();
}

void keyboard_set_layout(const kbd_layout *new_layout) { layout = new_layout ? new_layout : &kbd_layout_us; }

static uint32_t typematic_rate = DEFAULT_RATE, typematic_delay = DEFAULT_DELAY;

void keyboard_set_codepage(uint16_t new_codepage) { codepage = new_codepage; }

bool keyboard_set_typematic(uint32_t rate, uint32_t delay)
{
    if(rate < 1 || rate > 32 || delay < 1 || delay > 4) return false;

    typematic_rate  = rate;
    typematic_delay = delay;
    ps2kbd_set_typematic((uint8_t)((delay - 1) << 5 | (32 - rate)));

    return true;
}

void keyboard_get_typematic(uint32_t *rate, uint32_t *delay)
{
    *rate  = typematic_rate;
    *delay = typematic_delay;
}

void keyboard_on_break(keyboard_break_handler handler) { break_handler = handler; }

static keyboard_filter_function filter;
static uint32_t                 filtered;  ///< Words before this one have been through the filter.
static bool                     filtering;

void keyboard_set_filter(keyboard_filter_function function) { filter = function; }

void keyboard_filter_new(void)
{
    if(!filter || filtering) return;

    filtering = true;

    for(;;)
    {
        uint64_t saved = cpu_save_flags_and_disable();

        if((int32_t)(filtered - buffer_head) < 0) filtered = buffer_head;

        bool     more = filtered != buffer_tail;
        uint16_t word = more ? buffer[filtered % BUFFER_SIZE] : 0;

        cpu_restore_flags(saved);

        if(!more) break;

        // The filter runs with interrupts on; keys may arrive meanwhile, after this one.
        if(!filter(word))
        {
            filtered++;
            continue;
        }

        // Swallowed: the words after it move down by one.
        saved = cpu_save_flags_and_disable();

        for(uint32_t i = filtered; i + 1 != buffer_tail; i++) buffer[i % BUFFER_SIZE] = buffer[(i + 1) % BUFFER_SIZE];

        buffer_tail--;
        cpu_restore_flags(saved);
    }

    filtering = false;
}

bool keyboard_read(uint16_t *word)
{
    keyboard_filter_new();

    uint64_t saved = cpu_save_flags_and_disable();
    bool     any   = buffer_head != buffer_tail;

    if(any) *word = buffer[buffer_head++ % BUFFER_SIZE];

    cpu_restore_flags(saved);

    return any;
}

bool keyboard_peek(uint16_t *word)
{
    keyboard_filter_new();

    uint64_t saved = cpu_save_flags_and_disable();
    bool     any   = buffer_head != buffer_tail;

    if(any) *word = buffer[buffer_head % BUFFER_SIZE];

    cpu_restore_flags(saved);

    return any;
}

void keyboard_flush(void)
{
    uint64_t saved = cpu_save_flags_and_disable();

    buffer_head = buffer_tail;
    cpu_restore_flags(saved);
}

bool keyboard_stuff(uint16_t word) { return push(word); }