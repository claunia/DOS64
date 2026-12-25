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
 * Key events arrive from the PS/2 driver in its interrupt, and from the USB keyboards, and go through the access aids
 * (console/access.c, D237), which may hold them back, change them or make their own, before they reach the layout.
 * Modifiers and lock keys change the shift state, holding
 * Alt while typing a number on the keypad enters that character code, Ctrl+Alt+Del restarts the machine as on DOS,
 * Ctrl+Break and Pause are reported, and every other key is translated to a BIOS key word.
 *
 * KEYB installs a layout from KEYBOARD.SYS (kbd/keyfile.h), which is built for the active code page now and again
 * whenever the code page changes. Ctrl+Alt+F1 goes back to the US layout and Ctrl+Alt+F2 to the installed one, as with
 * MS-DOS's KEYB; on layouts with several alphabets, the layout's commands choose one (Alt with a Shift key, in
 * FreeDOS's layouts), and on those with two that have none, Alt+Left Shift chooses the first and Alt+Right Shift the
 * second. A dead key waits for the next key: the character they make together, or the dead key's own and then that
 * key's. The shift planes of FreeDOS layouts may also make a key type a string, or turn one of the layout's user flags
 * on or off, such as Kana Lock; the user flags are kept in the top byte of the shift state. A layout may also take a
 * lock key for itself in some shift states, as the Japanese layout makes Caps Lock without Shift the Eisu key, and give
 * a key something to do when it is released, as it turns Kana Lock off when that key is released.
 */

#include <base/string.h>
#include <kbd/keyfile.h>
#include <nls/codepage.h>

#include "arch/cpu.h"
#include "audio/beep.h"
#include "console/access.h"
#include "console/keyboard.h"
#include "console/keyevents.h"
#include "console/rawkeys.h"
#include "console/screen.h"
#include "console/serialkeys.h"
#include "console/showsounds.h"
#include "core/log.h"
#include "core/power.h"
#include "core/powersave.h"
#include "core/work.h"
#include "dev/mouse.h"
#include "dev/ps2kbd.h"
#include "dev/serial.h"
#include "dev/timer.h"
#include "mm/kheap.h"

#define DEFAULT_RATE  20  ///< MODE CON RATE=20: about 10 characters a second.
#define DEFAULT_DELAY 2   ///< MODE CON DELAY=2: half a second.

static const kbd_layout *volatile layout = &kbd_layout_us;
static uint16_t codepage                 = 437;  ///< The active code page, which layouts give characters in.

static kbd_file_layout       *installed;          ///< The record KEYB installed, or NULL.
static kbd_layout             built[2];           ///< The installed layout for the code page; one in use, one spare.
static unsigned               built_index;        ///< Which of built[] is the one in use.
static bool                   use_installed;      ///< False after Ctrl+Alt+F1.
static unsigned               layer;              ///< Of a layout with two alphabets.
static int                    pending_dead = -1;  ///< A dead key waiting for the next key.
static uint8_t                pending_scan;       ///< Its scan code.
static volatile uint32_t      flags;
static keyboard_break_handler break_handler;
static volatile bool          break_key;   ///< Ctrl+Break was pressed, for a debugger: set at once, not deferred.
static uint32_t               alt_number;  ///< Character code typed on the keypad while Alt is held.
static bool                   alt_number_active;

#define BUFFER_SIZE 64  ///< Key words the type-ahead buffer holds; the PC BIOS held 15.

static uint16_t          buffer[BUFFER_SIZE];
static uint8_t           buffer_shifts[BUFFER_SIZE];  ///< The shift state each key was typed with, its low byte.
static volatile uint32_t buffer_head;                 ///< Next word to read.
static volatile uint32_t buffer_tail;                 ///< Next free slot.

/** Adds a key word to the type-ahead buffer; a key typed into a full buffer is lost, as on the PC. */
static bool push(uint16_t word)
{
    uint64_t saved = cpu_save_flags_and_disable();
    bool     room  = buffer_tail - buffer_head < BUFFER_SIZE;

    if(room)
    {
        buffer_shifts[buffer_tail % BUFFER_SIZE] = (uint8_t)flags;
        buffer[buffer_tail++ % BUFFER_SIZE]      = word;
    }

    cpu_restore_flags(saved);

    return room;
}

/**
 * Key event mode (D252): what keys give goes to the event queue with the key that gave it, not to the type-ahead
 * buffer. The key words of the key being worked on are gathered here.
 */
static keyevents     key_queue;
static volatile bool keys_mode;
static uint16_t      given[8];
static uint32_t      given_count;

static void deliver(uint16_t word)
{
    if(!keys_mode)
        push(word);
    else if(given_count < sizeof(given) / sizeof(given[0]))
        given[given_count++] = word;
}

/// Other keyboards' LEDs (USB), and whether the PS/2 keyboard is there.
static keyboard_leds_function led_sinks[8];
static bool                   ps2_present;

static void update_leds(void)
{
    uint8_t leds = (flags & KBD_SCROLL_LOCK ? 1 : 0) | (flags & KBD_NUM_LOCK ? 2 : 0) | (flags & KBD_CAPS_LOCK ? 4 : 0);

    if(ps2_present) ps2kbd_set_leds(leds);

    for(int i = 0; i < 8; i++)
        if(led_sinks[i]) led_sinks[i](leds);
}

bool keyboard_add_leds(keyboard_leds_function function)
{
    for(int i = 0; i < 8; i++)
        if(!led_sinks[i])
        {
            led_sinks[i] = function;
            function((flags & KBD_SCROLL_LOCK ? 1 : 0) | (flags & KBD_NUM_LOCK ? 2 : 0) |
                     (flags & KBD_CAPS_LOCK ? 4 : 0));
            return true;
        }

    return false;
}

void keyboard_remove_leds(keyboard_leds_function function)
{
    for(int i = 0; i < 8; i++)
        if(led_sinks[i] == function) led_sinks[i] = NULL;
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

/** Carries out a command of the layout: choosing one of its layers, or turning a user flag on or off. */
static void layout_command(int command)
{
    if(command >= KBD_COMMAND_LAYER && command < KBD_COMMAND_LAYER + KBD_LAYERS_MAX)
    {
        unsigned wanted = (unsigned)(command - KBD_COMMAND_LAYER);

        if(installed && use_installed && wanted < kbd_file_layers(installed, codepage)) keyboard_set_layer(wanted);

        return;
    }

    if(command >= 0) flags = kbd_user_flags(flags, command);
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

    // The layout may give the key a command, such as choosing an alphabet, with the modifiers held before it.
    int command = event.released ? -1 : kbd_command_key(layout, event.key, flags);

    flags = event.released ? flags & ~bit : flags | bit;
    update_combined();

    if(command >= 0)
        layout_command(command);
    else if(!event.released && (bit & KBD_SHIFT) && (flags & KBD_ALT) && installed && use_installed &&
            kbd_file_layers(installed, codepage) == 2)
        keyboard_set_layer(bit == KBD_LEFT_SHIFT ? 0 : 1);  // Alt and a Shift key choose the alphabet of one with two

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

/** What releasing a key does: the layout may give it a key word or a command, and lock keys and Insert come up. */
static void on_release(kbd_event event)
{
    int      command;
    uint16_t word = kbd_release_key(layout, event.key, flags, &command);

    layout_command(command);

    if(word) deliver(word);

    lock(event);

    if(event.key == KEY_INSERT || event.key == KEY_KEYPAD_0) flags &= ~KBD_INSERT_DOWN;
}

static rawkeys       raw_queue;
static volatile bool raw_mode;
static volatile bool secure;  ///< LOCK's: no restart, no break and no hooks (D240).

/** Raw mode: the key goes to the event queue, and only the shift and lock state still follow it. */
static void on_raw_key(kbd_event event)
{
    uint16_t raw = (uint16_t)(event.key | (event.released ? DOS64_KEYBOARD_RELEASED : 0));
    uint32_t old = flags;

    flags = rawkeys_state(flags, raw);

    if((old ^ flags) & (KBD_SCROLL_LOCK | KBD_NUM_LOCK | KBD_CAPS_LOCK)) update_leds();

    // Ctrl+Alt+Del still restarts the computer, which is the way out of a program that hangs, unless it is locked.
    if(!secure && !event.released && (event.key == KEY_DELETE || event.key == KEY_KEYPAD_PERIOD) &&
       (flags & KBD_CTRL) && (flags & KBD_ALT))
    {
        work_defer(reboot_work, NULL);
        return;
    }

    rawkeys_add(&raw_queue, raw);
}

/** The shift state as key events give it: the BIOS's low byte, and which Ctrl and Alt keys are down. */
static uint32_t public_shifts(void)
{
    return (flags & 0xFF) | (flags & KBD_LEFT_CTRL_DOWN ? DOS64_KEY_LEFT_CTRL : 0) |
           (flags & KBD_LEFT_ALT_DOWN ? DOS64_KEY_LEFT_ALT : 0) |
           (flags & KBD_RIGHT_CTRL_DOWN ? DOS64_KEY_RIGHT_CTRL : 0) |
           (flags & KBD_RIGHT_ALT_DOWN ? DOS64_KEY_RIGHT_ALT : 0);
}

static void process_key(kbd_event event);

static void on_key(kbd_event event)
{
    if(raw_mode)
    {
        on_raw_key(event);
        return;
    }

    if(!keys_mode)
    {
        process_key(event);
        return;
    }

    // The key goes its usual way, and what it gave is queued with it, press or release.
    given_count = 0;
    process_key(event);
    keyevents_key(&key_queue, event.key, event.released, public_shifts(), timer_ticks(), given, given_count);
}

/** A key through the modifiers, the locks, the layout and its dead keys, to deliver() for the key words it gives. */
static void process_key(kbd_event event)
{
    if(modifier(event)) return;

    if(event.released)
    {
        on_release(event);
        return;
    }

    // A lock key is the layout's when it gives the key something of its own in this shift state.
    if(!kbd_layout_takes(layout, event.key, flags) && lock(event)) return;

    // Any key ends a pause, and is not otherwise used.
    if(flags & KBD_PAUSED)
    {
        flags &= ~KBD_PAUSED;
        return;
    }

    if(!secure && (event.key == KEY_DELETE || event.key == KEY_KEYPAD_PERIOD))
        if((flags & KBD_CTRL) && (flags & KBD_ALT))
        {
            work_defer(reboot_work, NULL);
            return;
        }

    if(!secure && (event.key == KEY_BREAK || (event.key == KEY_PAUSE && (flags & KBD_CTRL))))
    {
        // Like the BIOS: whatever was typed ahead is discarded and a zero key word is stored.
        buffer_head = buffer_tail;
        deliver(0x0000);
        break_key = true;
        work_defer(break_work, NULL);
        return;
    }

    if(event.key == KEY_PAUSE)
    {
        // A key like the others for a program that takes key events: nothing waits for the next key.
        if(keys_mode) return;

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

    // Ctrl+Alt+F1 and Ctrl+Alt+F2 switch between the US layout and the installed one.
    if((flags & KBD_CTRL) && (flags & KBD_ALT) && (event.key == KEY_F1 || event.key == KEY_F1 + 1))
    {
        keyboard_select(event.key != KEY_F1);
        return;
    }

    const kbd_layout *current = layout;
    uint8_t           result;
    int               command = kbd_command_key(current, event.key, flags);

    if(command >= 0)
    {
        layout_command(command);
        return;
    }

    // A string ends a waiting dead key, which gives its own character first.
    int string = kbd_string_key(current, event.key, flags);

    if(string >= 0)
    {
        if(pending_dead >= 0 && kbd_compose(current, pending_dead, ' ', &result))
            deliver((uint16_t)(pending_scan << 8 | result));

        pending_dead = -1;

        const uint8_t *chars;
        size_t         count = kbd_string(current, string, &chars);
        uint8_t        scan  = current->keys[event.key].scan ? current->keys[event.key].scan : event.key;

        for(size_t i = 0; i < count; i++) deliver((uint16_t)(scan << 8 | chars[i]));

        return;
    }

    int dead = kbd_dead_key(current, event.key, flags);

    if(dead >= 0)
    {
        // A dead key after another gives the first one's own character.
        if(pending_dead >= 0 && kbd_compose(current, pending_dead, ' ', &result))
            deliver((uint16_t)(pending_scan << 8 | result));

        pending_dead = dead;
        pending_scan = current->keys[event.key].scan ? current->keys[event.key].scan : event.key;
        return;
    }

    uint16_t word = kbd_translate(current, event.key, flags);

    if(!word) return;

    if(pending_dead >= 0)
    {
        uint8_t character = (uint8_t)word;
        int     waiting   = pending_dead;

        pending_dead = -1;

        if(character && character != 0xE0)
        {
            if(kbd_compose(current, waiting, character, &result))
            {
                deliver((uint16_t)((word & 0xFF00) | result));
                return;
            }

            if(kbd_compose(current, waiting, ' ', &result)) deliver((uint16_t)(pending_scan << 8 | result));
        }
    }

    deliver(word);
}

// ----- The access aids (D237)

static access_filter aids;

/** What the aids pass on goes to the layout. */
static void aid_key(void *context, kbd_event event)
{
    (void)context;
    on_key(event);
}

#define SIREN_STEPS 10  ///< The notes of a siren, 30 ms each: 300 ms from one end to the other.

/** The aids' sounds on the PC speaker: sirens that rise or fall, beeps, and a click. */
static void aid_sound(void *context, access_sound sound)
{
    (void)context;

    beep_note notes[BEEP_NOTES_MAX];
    unsigned  count = 0, sirens = 1;

    switch(sound)
    {
        case ACCESS_SOUND_ON_THRICE:
            sirens++;
            // fall through
        case ACCESS_SOUND_ON_TWICE:
            sirens++;
            // fall through
        case ACCESS_SOUND_ON:
        case ACCESS_SOUND_OFF:
            for(unsigned siren = 0; siren < sirens; siren++)
            {
                if(siren) notes[count++] = (beep_note){0, 100};

                for(unsigned i = 0; i < SIREN_STEPS; i++)
                {
                    unsigned step = sound == ACCESS_SOUND_OFF ? SIREN_STEPS - 1 - i : i;

                    notes[count++] = (beep_note){(uint16_t)(400 + step * 100), 30};
                }
            }

            break;
        case ACCESS_SOUND_WARNING:
            for(unsigned i = 0; i < 3; i++)
            {
                if(i) notes[count++] = (beep_note){0, 80};

                notes[count++] = (beep_note){1000, 60};
            }

            break;
        case ACCESS_SOUND_LOW_HIGH:
            notes[count++] = (beep_note){500, 60};
            notes[count++] = (beep_note){0, 20};
            notes[count++] = (beep_note){1500, 60};
            break;
        case ACCESS_SOUND_HIGH:
            notes[count++] = (beep_note){1500, 60};
            break;
        case ACCESS_SOUND_LOW:
            notes[count++] = (beep_note){500, 60};
            break;
        case ACCESS_SOUND_SHORT:
            notes[count++] = (beep_note){800, 120};
            break;
        case ACCESS_SOUND_LONG:
            notes[count++] = (beep_note){800, 700};
            break;
        case ACCESS_SOUND_CLICK:
            notes[count++] = (beep_note){1000, 4};
            break;
    }

    beep_notes(notes, count);

    // ShowSounds shows it, for as long as it sounds.
    uint32_t length = 0;

    for(unsigned i = 0; i < count; i++) length += notes[i].milliseconds;

    showsounds_show(access_sound_shown(sound), length);
}

const access_settings *keyboard_access_settings(void) { return &aids.settings; }

void keyboard_mouse_used(void) { access_activity(&aids, timer_ticks()); }

void keyboard_access_set(const access_settings *settings)
{
    uint64_t flags = cpu_save_flags_and_disable();

    access_set(&aids, settings);
    cpu_restore_flags(flags);
}

/** Whether the layout has a lock key's lock on, for ToggleKeys. */
static bool aid_lock(void *context, uint8_t key)
{
    (void)context;

    switch(key)
    {
        case KEY_CAPS_LOCK:
            return flags & KBD_CAPS_LOCK;
        case KEY_NUM_LOCK:
            return flags & KBD_NUM_LOCK;
        case KEY_SCROLL_LOCK:
            return flags & KBD_SCROLL_LOCK;
        default:
            return false;
    }
}

/** A mouse of the aids' own, so that MouseKeys and SerialKeys work with or without one on the computer. */
typedef struct
{
    const char   *name;
    volatile int  device;  ///< Once registered.
    volatile bool asked;
} aid_mouse_device;

static aid_mouse_device mousekeys_mouse = {"MouseKeys", -1, false}, serialkeys_mouse = {"SerialKeys", -1, false};

/** An aid's mouse is registered outside interrupts, the first time the aid moves it. */
static void aid_mouse_register(void *argument)
{
    aid_mouse_device *m = argument;

    m->device = mouse_register(m->name, DOS64_MOUSE_PS2, 0, 2, false);
}

/** Whether the aid's mouse is there to move; the first time, it is asked for. */
static bool aid_mouse_ready(aid_mouse_device *m)
{
    if(m->device >= 0) return true;

    if(!m->asked) m->asked = work_defer(aid_mouse_register, m);

    return false;
}

static uint32_t mouse_bits(uint8_t buttons)
{ return (buttons & ACCESS_MOUSE_LEFT ? MOUSE_LEFT : 0) | (buttons & ACCESS_MOUSE_RIGHT ? MOUSE_RIGHT : 0); }

/** MouseKeys moves its mouse. */
static void aid_mouse(void *context, int32_t dx, int32_t dy, uint8_t buttons)
{
    (void)context;

    if(aid_mouse_ready(&mousekeys_mouse)) mouse_report_pixels(mousekeys_mouse.device, dx, dy, mouse_bits(buttons));
}

// ----- SerialKeys (D237)

static serialkeys        serial_aid;
static uint8_t           serial_buttons;  ///< The buttons SerialKeys holds down.
static int32_t           anchor_x, anchor_y;
static bool              anchored;
static volatile int      serial_index = -1;  ///< The port SerialKeys listens to, 0 for COM1, or -1.
static volatile uint32_t serial_speed;
static volatile bool     serial_queued;
static volatile uint32_t serial_settings_baud;  ///< The settings' speed the port was last set from.

static void physical_key(kbd_event event);

static void sk_key(void *context, uint8_t key, bool released)
{
    (void)context;
    physical_key((kbd_event){.key = key, .released = released});
}

static void sk_move(void *context, int32_t dx, int32_t dy)
{
    (void)context;

    if(aid_mouse_ready(&serialkeys_mouse))
        mouse_report_pixels(serialkeys_mouse.device, dx, dy, mouse_bits(serial_buttons));
}

static void sk_buttons(void *context, uint8_t buttons)
{
    serial_buttons = buttons;
    sk_move(context, 0, 0);
}

static void sk_goto(void *context, int32_t x, int32_t y)
{
    (void)context;
    mouse_set_position(mouse_begin(), x, y);
    mouse_end();
}

/** mouanchor: keeps where the pointer is, or goes back to the place kept. */
static void sk_anchor(void *context)
{
    (void)context;

    mouse_state *m = mouse_begin();

    if(anchored)
        mouse_set_position(m, anchor_x, anchor_y);
    else
    {
        anchor_x = mouse_x(m);
        anchor_y = mouse_y(m);
    }

    anchored = !anchored;
    mouse_end();
}

static void aid_sound(void *context, access_sound sound);

static void sk_sound(void *context, bool reset) { aid_sound(context, reset ? ACCESS_SOUND_LONG : ACCESS_SOUND_SHORT); }

static void sk_byte(void *context, uint8_t byte, bool error)
{
    (void)context;
    serialkeys_byte(&serial_aid, byte, error);
}

/** Takes the port the settings name, or gives it back, and sets its speed: 8 data bits, no parity, 1 stop bit. */
static void serial_work(void *argument)
{
    (void)argument;
    serial_queued = false;

    const access_settings *s     = &aids.settings;
    int                    index = s->serial && s->serial_port >= 1 && s->serial_port <= 4 ? s->serial_port - 1 : -1;

    if(index != serial_index && serial_index >= 0)
    {
        serial_listen((unsigned)serial_index, NULL, NULL);
        serialkeys_reset(&serial_aid);
    }

    if(index >= 0 && !serial_listen((unsigned)index, sk_byte, NULL)) index = -1;

    serial_index         = index;
    serial_settings_baud = s->serial_baud;

    if(index < 0) return;

    dos64_port_settings port;

    if(serial_get((unsigned)index, &port) < 0) return;

    port.baud        = serial_speed ? serial_speed : s->serial_baud;
    port.data_bits   = 8;
    port.parity      = DOS64_PARITY_NONE;
    port.stop_halves = 2;
    port.flow        = 0;
    port.rts         = DOS64_SIGNAL_ON;
    port.dtr         = DOS64_SIGNAL_ON;
    serial_set((unsigned)index, &port);
}

/** baudrate, or a reset: the port's speed changes, the settings' staying as they are. */
static void sk_baud(void *context, uint32_t baud)
{
    (void)context;
    serial_speed = baud;

    if(!serial_queued) serial_queued = work_defer(serial_work, NULL);
}

/** The aids' time, for the keys they wait on. */ /** The aids' time, for the keys they wait on. */
static void aid_tick(uint64_t ticks)
{
    access_tick(&aids, ticks);

    // SerialKeys follows its settings: its port taken or given back, at their speed.
    int wanted = aids.settings.serial && aids.settings.serial_port >= 1 && aids.settings.serial_port <= 4
                     ? aids.settings.serial_port - 1
                     : -1;

    if((wanted != serial_index || (wanted >= 0 && aids.settings.serial_baud != serial_settings_baud)) && !serial_queued)
    {
        serial_speed  = 0;
        serial_queued = work_defer(serial_work, NULL);
    }
}

/** Every keyboard's keys, PS/2 and USB, go through the aids first. */
/** A key of any keyboard: PS/2, USB or SerialKeys'. */
static int woken_key = -1;  ///< The key that showed the blank screen again, held, kept from the program (D406).

static void physical_key(kbd_event event)
{
    // A key that shows the blank screen again is not typed, nor its repeats, until it is let go.
    if(woken_key == event.key)
    {
        if(event.released) woken_key = -1;

        return;
    }

    if(power_input() && !event.released)
    {
        woken_key = event.key;
        return;
    }

    // Esc takes the start-up logo away, to show what DOS64 wrote behind it, and goes no further (D271).
    if(event.key == KEY_ESCAPE && screen_logo_shown())
    {
        if(!event.released) screen_logo_hide();

        return;
    }

    access_event(&aids, event, timer_ticks());
}

void keyboard_key(kbd_event event) { physical_key(event); }

void keyboard_set_mode(int mode)
{
    uint64_t saved = cpu_save_flags_and_disable();
    uint16_t unread[RAWKEYS_SIZE];
    size_t   count = 0;
    uint32_t state = flags;

    // The raw events nobody read are keys typed for the next reader: they go through the layout once the mode has
    // changed, from the shift and lock state they were typed in (D363).
    if(raw_mode && mode != DOS64_KEYBOARD_MODE_RAW) count = rawkeys_take(&raw_queue, unread, RAWKEYS_SIZE, &state);

    raw_mode  = mode == DOS64_KEYBOARD_MODE_RAW;
    keys_mode = mode == DOS64_KEYBOARD_MODE_KEYS;
    keyevents_reset(&key_queue);
    given_count  = 0;
    pending_dead = -1;
    flags &= ~(uint32_t)KBD_PAUSED;

    // The modifiers and the locks follow the keys in every mode, so a key held across the change, as Shift while
    // a capital is typed, stays held.
    if(count)
    {
        flags = (flags & ~rawkeys_state_bits()) | (state & rawkeys_state_bits());

        for(size_t i = 0; i < count; i++)
            on_key((kbd_event){.key = (uint8_t)unread[i], .released = (unread[i] & DOS64_KEYBOARD_RELEASED) != 0});
    }

    rawkeys_reset(&raw_queue, flags);

    cpu_restore_flags(saved);
}

int keyboard_mode(void)
{ return raw_mode ? DOS64_KEYBOARD_MODE_RAW : keys_mode ? DOS64_KEYBOARD_MODE_KEYS : DOS64_KEYBOARD_MODE_NORMAL; }

size_t keyboard_keys_read(dos64_key_event *events, size_t count)
{
    uint64_t saved = cpu_save_flags_and_disable();
    size_t   taken = keyevents_read(&key_queue, events, count);

    cpu_restore_flags(saved);

    return taken;
}

bool keyboard_keys_waiting(void) { return keyevents_waiting(&key_queue); }

void keyboard_set_secure(bool on) { secure = on; }

bool keyboard_secure(void) { return secure; }

size_t keyboard_raw_read(uint16_t *events, size_t count)
{
    uint64_t saved = cpu_save_flags_and_disable();
    size_t   taken = rawkeys_read(&raw_queue, events, count);

    cpu_restore_flags(saved);

    return taken;
}

bool keyboard_init(void)
{
    flags = KBD_NUM_LOCK;
    access_init(&aids, aid_key, aid_sound, aid_lock, aid_mouse, NULL);
    serialkeys_init(&serial_aid, &(serialkeys_outputs){.key           = sk_key,
                                                       .mouse_move    = sk_move,
                                                       .mouse_goto    = sk_goto,
                                                       .mouse_buttons = sk_buttons,
                                                       .mouse_anchor  = sk_anchor,
                                                       .baud          = sk_baud,
                                                       .sound         = sk_sound});

    if(!timer_on_tick(aid_tick)) klog("console", "the access aids have no timer");

    // Without a PS/2 keyboard the layer still takes the keys of others (USB).
    ps2_present = ps2kbd_init(physical_key);

    if(!ps2_present) klog("console", "no PS/2 keyboard");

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

void keyboard_set_layout(const kbd_layout *new_layout)
{
    pending_dead = -1;
    flags &= ~(0xFFU << KBD_USER_FLAGS_SHIFT);  // The user flags are the layout's.
    layout = new_layout ? new_layout : &kbd_layout_us;
}

static uint32_t typematic_rate = DEFAULT_RATE, typematic_delay = DEFAULT_DELAY;

/** Builds the installed layout for the code page and layer into the spare buffer, then makes it the one in use. */
static void rebuild(void)
{
    if(!installed) return;

    const nls_codepage *cp    = nls_codepage_find(codepage);
    unsigned            spare = built_index ^ 1;

    if(layer >= kbd_file_layers(installed, codepage)) layer = 0;

    kbd_file_build(installed, layer, cp ? cp : nls_codepage_find(437), &built[spare]);

    uint64_t saved = cpu_save_flags_and_disable();

    built_index = spare;

    if(use_installed) keyboard_set_layout(&built[spare]);

    cpu_restore_flags(saved);
}

void keyboard_set_codepage(uint16_t new_codepage)
{
    codepage = new_codepage;
    rebuild();
}

bool keyboard_install(const void *record, size_t size)
{
    if(!record)
    {
        uint64_t saved = cpu_save_flags_and_disable();

        keyboard_set_layout(&kbd_layout_us);
        cpu_restore_flags(saved);

        kfree(installed);
        installed     = NULL;
        use_installed = false;
        return true;
    }

    kbd_file_layout *copy = kmalloc(size);

    if(!copy) return false;

    base_memcpy(copy, record, size);

    if(!kbd_file_check(copy, size))
    {
        kfree(copy);
        return false;
    }

    uint64_t saved = cpu_save_flags_and_disable();

    keyboard_set_layout(&kbd_layout_us);
    cpu_restore_flags(saved);

    kfree(installed);
    installed     = copy;
    use_installed = true;
    layer         = 0;
    rebuild();

    klog("keyboard", "layout %.8s for code page %u", copy->name, codepage);

    return true;
}

void keyboard_select(bool installed_layout)
{
    if(installed_layout && !installed) return;

    use_installed = installed_layout;
    keyboard_set_layout(installed_layout ? &built[built_index] : &kbd_layout_us);
}

void keyboard_set_layer(unsigned new_layer)
{
    if(new_layer == layer) return;

    layer = new_layer;
    rebuild();
}

void keyboard_info(dos64_keyb_info *info)
{
    base_memset(info, 0, sizeof(*info));
    info->codepage = codepage;

    if(!installed) return;

    base_memcpy(info->name, installed->name, sizeof(installed->name));
    info->installed = 1;
    info->active    = use_installed;
    info->layer     = (uint8_t)layer;
    info->id        = installed->id;

    for(unsigned i = 0; i < 8 && i < KBD_FILE_CODEPAGES; i++) info->codepages[i] = installed->codepages[i];
}

bool keyboard_set_typematic(uint32_t rate, uint32_t delay)
{
    if(rate < 1 || rate > 32 || delay < 1 || delay > 4) return false;

    typematic_rate  = rate;
    typematic_delay = delay;
    if(ps2_present) ps2kbd_set_typematic((uint8_t)((delay - 1) << 5 | (32 - rate)));

    return true;
}

void keyboard_get_typematic(uint32_t *rate, uint32_t *delay)
{
    *rate  = typematic_rate;
    *delay = typematic_delay;
}

void keyboard_on_break(keyboard_break_handler handler) { break_handler = handler; }

bool keyboard_break_key_pending(void) { return break_key; }

bool keyboard_take_break_key(void) { return __atomic_exchange_n(&break_key, false, __ATOMIC_SEQ_CST); }

static keyboard_filter_function filter;
static uint32_t                 filtered;  ///< Words before this one have been through the filter.
static bool                     filtering;
static uint8_t                  filter_shifts;  ///< The shift state of the word in the filter.

void keyboard_set_filter(keyboard_filter_function function) { filter = function; }

void keyboard_filter_new(void)
{
    if(!filter || filtering || secure) return;

    filtering = true;

    for(;;)
    {
        uint64_t saved = cpu_save_flags_and_disable();

        if((int32_t)(filtered - buffer_head) < 0) filtered = buffer_head;

        bool     more = filtered != buffer_tail;
        uint16_t word = more ? buffer[filtered % BUFFER_SIZE] : 0;

        filter_shifts = more ? buffer_shifts[filtered % BUFFER_SIZE] : 0;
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

        for(uint32_t i = filtered; i + 1 != buffer_tail; i++)
        {
            buffer[i % BUFFER_SIZE]        = buffer[(i + 1) % BUFFER_SIZE];
            buffer_shifts[i % BUFFER_SIZE] = buffer_shifts[(i + 1) % BUFFER_SIZE];
        }

        buffer_tail--;
        cpu_restore_flags(saved);
    }

    filtering = false;
}

uint8_t keyboard_key_shifts(void) { return filtering ? filter_shifts : (uint8_t)flags; }

bool keyboard_insert(uint16_t word)
{
    uint64_t saved = cpu_save_flags_and_disable();
    bool     room  = buffer_tail - buffer_head < BUFFER_SIZE;

    if(room)
    {
        if((int32_t)(filtered - buffer_head) < 0) filtered = buffer_head;

        // The words the filter has not seen move up by one, and the new one goes before them, as seen.
        for(uint32_t i = buffer_tail; i != filtered; i--)
        {
            buffer[i % BUFFER_SIZE]        = buffer[(i - 1) % BUFFER_SIZE];
            buffer_shifts[i % BUFFER_SIZE] = buffer_shifts[(i - 1) % BUFFER_SIZE];
        }

        buffer[filtered % BUFFER_SIZE]        = word;
        buffer_shifts[filtered % BUFFER_SIZE] = 0;
        filtered++;
        buffer_tail++;
    }

    cpu_restore_flags(saved);

    return room;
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