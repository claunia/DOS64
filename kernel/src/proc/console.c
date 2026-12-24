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
 * @file console.c
 * @brief The console syscalls: character and line input and output through the standard handles.
 *
 * As INT 21h functions 01h to 0Ch did, they read standard input and write standard output, so they follow
 * redirection: with CON as standard input they take keys, with a file they take its bytes. Line input edits on CON with
 * the DOS keys, and from a file takes everything up to the end of the line.
 */

#include <base/string.h>

#include "console/con.h"
#include "console/keyboard.h"
#include "console/screen.h"
#include "core/syscall.h"
#include "core/work.h"
#include "dev/timer.h"
#include "proc/break.h"
#include "proc/files.h"
#include "proc/handles.h"
#include "proc/process.h"
#include "proc/syscalls.h"

#define LINE_BYTES 1024  ///< 255 characters of three UTF-8 bytes each, at most.

/** True when standard input is the console itself. */
static bool input_is_console(void)
{
    open_file *f = handle_get(process_current(), DOS64_STDIN);

    return f && f->device && !base_strcmp(f->device->name, "CON");
}

static int64_t sys_console_read(syscall_frame *frame)
{
    bool echo = SYSCALL_ARG0(frame) & DOS64_CONSOLE_ECHO;

    // Ctrl-C at the keyboard is a break in cooked mode, as with INT 21h functions 01h and 08h.
    if(input_is_console())
    {
        int c = con_read_char(echo, !con_is_raw(), con_is_utf8());

        if(c < 0) break_take(false);

        return c & 0xFF;
    }

    uint8_t c;
    int64_t read = files_read(DOS64_STDIN, &c, 1);

    if(read <= 0) return read < 0 ? read : SYSCALL_ERROR(DOS64_E_READ_FAULT);

    if(echo) files_write(DOS64_STDOUT, &c, 1);

    return c;
}

static int64_t sys_console_status(syscall_frame *frame)
{
    (void)frame;

    open_file *f = handle_get(process_current(), DOS64_STDIN);

    if(!f) return 0;

    if(f->device) return f->device->input_ready(f->device) ? 1 : 0;

    return f->ifs.fsi.sfi_positionl < f->ifs.fsi.sfi_sizel ? 1 : 0;
}

static int64_t sys_console_write(syscall_frame *frame)
{
    const void *buffer = (const void *)SYSCALL_ARG0(frame);
    size_t      length = SYSCALL_ARG1(frame);

    if(!user_access(buffer, length, false)) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    return files_write(DOS64_STDOUT, buffer, length);
}

/** True when standard input is a device other than the console, such as a serial terminal after CTTY COM2. */
static bool input_is_device(void)
{
    open_file *f = handle_get(process_current(), DOS64_STDIN);

    return f && f->device;
}

/// A device's line ended with a carriage return: a line feed starting the next one belongs to it.
static bool skip_feed;

/**
 * Reads a line from a device as DOS's buffered input did from AUX: what is typed is echoed to standard output,
 * Backspace erases, a carriage return or a line feed ends the line without waiting for more, and Ctrl-C is a break.
 */
static int device_line(char *line, size_t room)
{
    int     n = 0;
    uint8_t c = 0;

    while(files_read(DOS64_STDIN, &c, 1) == 1)
    {
        if(skip_feed)
        {
            skip_feed = false;

            if(c == '\n') continue;
        }

        if(c == '\r' || c == '\n') break;

        if(c == 3)
        {
            files_write(DOS64_STDOUT, "^C\r\n", 4);
            break_take(true);
            return 0;
        }

        if(c == 8 || c == 127)
        {
            // A whole character, whatever its UTF-8 bytes.
            while(n && (line[n - 1] & 0xC0) == 0x80) n--;

            if(n)
            {
                n--;
                files_write(DOS64_STDOUT, "\b \b", 3);
            }

            continue;
        }

        if((size_t)n < room)
        {
            line[n++] = (char)c;
            files_write(DOS64_STDOUT, &c, 1);
        }
    }

    skip_feed = c == '\r';
    files_write(DOS64_STDOUT, "\r\n", 2);

    return n;
}

static int64_t sys_console_line(syscall_frame *frame)
{
    char  *out  = (char *)SYSCALL_ARG0(frame);
    size_t size = SYSCALL_ARG1(frame);
    char   line[LINE_BYTES + 1];
    int    n = 0;

    if(!size || !user_access(out, size, true)) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    // A template given, the line to edit, takes the previous line's place.
    if(SYSCALL_ARG2(frame) && input_is_console())
    {
        int64_t length = user_string(line, (const char *)SYSCALL_ARG2(frame), sizeof(line));

        if(length == SYSCALL_ERROR(DOS64_E_BAD_POINTER)) return length;

        if(length >= 0) con_set_template(line, (size_t)length, con_is_utf8());
    }

    size_t room = size - 1 < LINE_BYTES ? size - 1 : LINE_BYTES;

    if(input_is_console())
    {
        n = con_read_line(line, room + 1, con_is_utf8());

        if(n < 0)
        {
            break_take(true);
            n = 0;
        }

        con_write("\r\n", 2);
    }
    else if(input_is_device())
        n = device_line(line, room);
    else
    {
        // Up to the end of the line, which is not kept; a line feed after a carriage return goes with it.
        uint8_t c;

        while(files_read(DOS64_STDIN, &c, 1) == 1 && c != '\r' && c != '\n')
            if((size_t)n < room) line[n++] = (char)c;

        if(c == '\r' && files_read(DOS64_STDIN, &c, 1) == 1 && c != '\n')
        {
            open_file *f = handle_get(process_current(), DOS64_STDIN);

            if(f && f->is_file) f->ifs.fsi.sfi_positionl--;
        }
    }

    line[n] = '\0';
    base_memcpy(out, line, (size_t)n + 1);

    return n;
}

static int64_t sys_console_mode(syscall_frame *frame)
{
    bool was = con_is_raw();

    con_set_raw(SYSCALL_ARG0(frame) & DOS64_CONSOLE_RAW);

    return was ? DOS64_CONSOLE_RAW : 0;
}

static int64_t sys_console_ansi(syscall_frame *frame)
{
    (void)frame;

    return con_has_filter() ? 1 : 0;
}

static int64_t sys_console_encoding(syscall_frame *frame)
{
    process *p   = process_current();
    int64_t  old = p->console_codepage ? DOS64_CONSOLE_CODEPAGE : DOS64_CONSOLE_UTF8;
    int64_t  set = (int64_t)SYSCALL_ARG0(frame);

    if(set == DOS64_CONSOLE_UTF8 || set == DOS64_CONSOLE_CODEPAGE)
    {
        p->console_codepage = set == DOS64_CONSOLE_CODEPAGE;
        con_set_utf8(!p->console_codepage);
    }
    else if(set >= 0)
        return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    return old;
}

static int64_t sys_console_flush(syscall_frame *frame)
{
    (void)frame;

    con_flush_input();

    return 0;
}

static int64_t sys_console_attribute(syscall_frame *frame)
{
    int64_t wanted = (int64_t)SYSCALL_ARG0(frame);
    uint8_t old    = screen_attribute();

    if(wanted >= 0) screen_set_attribute((uint8_t)wanted);

    return old;
}

static int64_t sys_keyboard_state(syscall_frame *frame)
{
    int64_t wanted = (int64_t)SYSCALL_ARG0(frame);

    if(wanted >= 0) keyboard_set_locks((uint32_t)wanted & (KBD_SCROLL_LOCK | KBD_NUM_LOCK | KBD_CAPS_LOCK));

    // The public flags are the BIOS's, which the keyboard's low ones are.
    return keyboard_shift_flags() & 0xFF;
}

static int64_t sys_keyboard_stuff(syscall_frame *frame)
{ return keyboard_stuff((uint16_t)SYSCALL_ARG0(frame)) ? 0 : SYSCALL_ERROR(DOS64_E_GENERAL_FAILURE); }

static int64_t sys_keyboard_insert(syscall_frame *frame)
{
    const uint16_t *words = (const uint16_t *)SYSCALL_ARG0(frame);
    uint64_t        count = SYSCALL_ARG1(frame), done = 0;

    if(count > 0x10000 || !user_access(words, count * sizeof(uint16_t), false))
        return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    while(done < count && keyboard_insert(words[done])) done++;

    return (int64_t)done;
}

static int64_t sys_keyboard_key_shifts(syscall_frame *frame)
{
    (void)frame;

    return keyboard_key_shifts();
}

static int64_t sys_console_overlay(syscall_frame *frame)
{
    const uint16_t *cells  = (const uint16_t *)SYSCALL_ARG3(frame);
    uint64_t        count  = SYSCALL_ARG4(frame);
    int64_t         cursor = (int64_t)SYSCALL_ARG5(frame);

    if(count > 0x10000 || !user_access(cells, count * sizeof(uint16_t), false))
        return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    // The overlays after the programs' are the kernel's.
    if(SYSCALL_ARG0(frame) >= SCREEN_PROGRAM_OVERLAYS) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(cursor < -1 || cursor > (int64_t)count ||
       !screen_set_overlay((uint32_t)SYSCALL_ARG0(frame), (uint32_t)SYSCALL_ARG1(frame), (uint32_t)SYSCALL_ARG2(frame),
                           cells, (uint32_t)count, (int32_t)cursor))
        return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    return 0;
}

static uint64_t raw_owner;  ///< The process that put the keyboard in raw or key event mode.

static int64_t sys_keyboard_raw(syscall_frame *frame)
{
    int64_t mode = (int64_t)SYSCALL_ARG0(frame);
    int64_t old  = keyboard_mode();

    if(mode == -1) return old;

    if(mode != DOS64_KEYBOARD_MODE_NORMAL && mode != DOS64_KEYBOARD_MODE_RAW && mode != DOS64_KEYBOARD_MODE_KEYS)
        return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    keyboard_set_mode((int)mode);
    raw_owner = mode != DOS64_KEYBOARD_MODE_NORMAL ? process_current()->id : 0;

    return old;
}

/** DOS64_SYS_KEYBOARD_KEYS: the key events of key event mode, waiting for the first when asked (D252). */
static int64_t sys_keyboard_keys(syscall_frame *frame)
{
    dos64_key_event *events = (dos64_key_event *)SYSCALL_ARG0(frame);
    uint64_t         count = SYSCALL_ARG1(frame), wait = SYSCALL_ARG2(frame);

    if(count > 0x10000 || !user_access(events, count * sizeof(dos64_key_event), true))
        return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    if(!count) return 0;

    // A program reading the keyboard needs its screen seen (D271).
    screen_logo_hide();

    uint64_t start = timer_ticks();
    size_t   taken;

    // What the program wrote is shown while it waits, as when it waits for a character.
    while(!(taken = keyboard_keys_read(events, count)) && wait && keyboard_mode() == DOS64_KEYBOARD_MODE_KEYS &&
          (wait == DOS64_KEYBOARD_WAIT || timer_ticks() - start < wait))
    {
        con_flush_text();
        screen_flush();
        kernel_wait();
    }

    return (int64_t)taken;
}

static uint64_t secure_owner;  ///< The process that put the keyboard in secure mode (D240).

static int64_t sys_keyboard_secure(syscall_frame *frame)
{
    int64_t mode = (int64_t)SYSCALL_ARG0(frame);
    int64_t old  = keyboard_secure() ? 1 : 0;

    if(mode == -1) return old;
    if(mode != 0 && mode != 1) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    keyboard_set_secure(mode == 1);
    secure_owner = mode == 1 ? process_current()->id : 0;

    return old;
}

static int64_t sys_keyboard_events(syscall_frame *frame)
{
    uint16_t *events = (uint16_t *)SYSCALL_ARG0(frame);
    uint64_t  count  = SYSCALL_ARG1(frame);

    if(count > 0x10000 || !user_access(events, count * sizeof(uint16_t), true))
        return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    screen_logo_hide();
    return (int64_t)keyboard_raw_read(events, count);
}

static int64_t sys_keyboard_read(syscall_frame *frame)
{
    (void)frame;

    uint16_t word;

    screen_logo_hide();
    return keyboard_read(&word) ? word : SYSCALL_ERROR(DOS64_E_NOT_READY);
}

void console_process_ended(uint64_t process_id)
{
    // A LOCK that ended, however it ended, gives the keyboard back.
    if(secure_owner == process_id)
    {
        secure_owner = 0;
        keyboard_set_secure(false);
    }

    if(raw_owner != process_id) return;

    raw_owner = 0;
    keyboard_set_mode(DOS64_KEYBOARD_MODE_NORMAL);
}

// ----- The keyboard's access aids (D237)

static void access_out(const access_settings *s, dos64_access_settings *d)
{
    *d = (dos64_access_settings){.size                  = sizeof(*d),
                                 .sticky                = s->sticky,
                                 .sticky_sound_on_off   = s->sticky_sound_on_off,
                                 .sticky_sound_modifier = s->sticky_sound_modifier,
                                 .sticky_click          = s->sticky_click,
                                 .sticky_two_keys_off   = s->sticky_two_keys_off,
                                 .sticky_lock           = s->sticky_lock,
                                 .mouse                 = s->mouse,
                                 .mouse_sound           = s->mouse_sound,
                                 .toggle                = s->toggle,
                                 .toggle_sound_on_off   = s->toggle_sound_on_off,
                                 .response              = s->response,
                                 .response_sound        = s->response_sound,
                                 .slow_click            = s->slow_click,
                                 .show_note             = s->show_note,
                                 .show_flash            = s->show_flash,
                                 .serial                = s->serial,
                                 .serial_port           = s->serial_port,
                                 .timeout               = s->timeout,
                                 .timeout_sound         = s->timeout_sound,
                                 .mouse_speed           = s->mouse_speed,
                                 .mouse_ramp            = s->mouse_ramp,
                                 .repeat_rate           = s->repeat_rate,
                                 .repeat_delay          = s->repeat_delay,
                                 .slow                  = s->slow,
                                 .bounce                = s->bounce,
                                 .serial_baud           = s->serial_baud,
                                 .timeout_minutes       = s->timeout_minutes};
}

/** The settings a program gave, checked; false for a value out of its range. */
static bool access_in(const dos64_access_settings *d, access_settings *s)
{
    const uint8_t flags[] = {d->sticky,
                             d->sticky_sound_on_off,
                             d->sticky_sound_modifier,
                             d->sticky_click,
                             d->sticky_two_keys_off,
                             d->sticky_lock,
                             d->mouse,
                             d->mouse_sound,
                             d->toggle,
                             d->toggle_sound_on_off,
                             d->response,
                             d->response_sound,
                             d->slow_click,
                             d->show_note,
                             d->show_flash,
                             d->serial,
                             d->timeout,
                             d->timeout_sound};

    for(size_t i = 0; i < sizeof(flags); i++)
        if(flags[i] > 1) return false;

    bool baud = d->serial_baud == 300 || d->serial_baud == 600 || d->serial_baud == 1200 || d->serial_baud == 2400 ||
                d->serial_baud == 4800 || d->serial_baud == 9600;

    if(!baud || d->serial_port < 1 || d->serial_port > 4 || d->mouse_speed < 1 || d->mouse_speed > 1000 ||
       d->mouse_ramp < 100 || d->mouse_ramp > 10000 || d->repeat_rate > 10000 || d->repeat_delay < 100 ||
       d->repeat_delay > 10000 || d->slow > 10000 || d->bounce > 10000 || d->timeout_minutes < 1 ||
       d->timeout_minutes > 240)
        return false;

    *s = (access_settings){.sticky                = d->sticky,
                           .sticky_sound_on_off   = d->sticky_sound_on_off,
                           .sticky_sound_modifier = d->sticky_sound_modifier,
                           .sticky_click          = d->sticky_click,
                           .sticky_two_keys_off   = d->sticky_two_keys_off,
                           .sticky_lock           = d->sticky_lock,
                           .toggle                = d->toggle,
                           .toggle_sound_on_off   = d->toggle_sound_on_off,
                           .response              = d->response,
                           .response_sound        = d->response_sound,
                           .repeat_rate           = d->repeat_rate,
                           .repeat_delay          = d->repeat_delay,
                           .slow                  = d->slow,
                           .slow_click            = d->slow_click,
                           .bounce                = d->bounce,
                           .mouse                 = d->mouse,
                           .mouse_sound           = d->mouse_sound,
                           .mouse_speed           = d->mouse_speed,
                           .mouse_ramp            = d->mouse_ramp,
                           .show_note             = d->show_note,
                           .show_flash            = d->show_flash,
                           .serial                = d->serial,
                           .serial_port           = d->serial_port,
                           .serial_baud           = d->serial_baud,
                           .timeout               = d->timeout,
                           .timeout_minutes       = d->timeout_minutes,
                           .timeout_sound         = d->timeout_sound};
    return true;
}

static int64_t sys_access_get(syscall_frame *frame)
{
    dos64_access_settings out;
    access_settings       now;
    uint32_t              size;

    if(user_read(&size, (const void *)SYSCALL_ARG0(frame), sizeof(size)) < 0) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);
    if(size != sizeof(out)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(SYSCALL_ARG1(frame))
        access_defaults(&now);
    else
        now = *keyboard_access_settings();

    access_out(&now, &out);

    return user_write((void *)SYSCALL_ARG0(frame), &out, sizeof(out));
}

static int64_t sys_access_set(syscall_frame *frame)
{
    dos64_access_settings in;
    access_settings       settings;

    if(user_read(&in, (const void *)SYSCALL_ARG0(frame), sizeof(in)) < 0) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);
    if(in.size != sizeof(in) || !access_in(&in, &settings)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    keyboard_access_set(&settings);
    return 0;
}

static int64_t sys_keyboard_typematic(syscall_frame *frame)
{
    uint32_t rate, delay;

    keyboard_get_typematic(&rate, &delay);

    int64_t old = rate | delay << 8;

    if(SYSCALL_ARG0(frame) || SYSCALL_ARG1(frame))
    {
        uint32_t new_rate  = SYSCALL_ARG0(frame) ? (uint32_t)SYSCALL_ARG0(frame) : rate;
        uint32_t new_delay = SYSCALL_ARG1(frame) ? (uint32_t)SYSCALL_ARG1(frame) : delay;

        if(SYSCALL_ARG0(frame) > 32 || SYSCALL_ARG1(frame) > 4 || !keyboard_set_typematic(new_rate, new_delay))
            return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);
    }

    return old;
}

void console_syscalls_init(void)
{
    syscall_register(DOS64_SYS_CONSOLE_READ, sys_console_read);
    syscall_register(DOS64_SYS_CONSOLE_STATUS, sys_console_status);
    syscall_register(DOS64_SYS_CONSOLE_WRITE, sys_console_write);
    syscall_register(DOS64_SYS_CONSOLE_LINE, sys_console_line);
    syscall_register(DOS64_SYS_CONSOLE_MODE, sys_console_mode);
    syscall_register(DOS64_SYS_CONSOLE_FLUSH, sys_console_flush);
    syscall_register(DOS64_SYS_CONSOLE_ATTRIBUTE, sys_console_attribute);
    syscall_register(DOS64_SYS_KEYBOARD_STATE, sys_keyboard_state);
    syscall_register(DOS64_SYS_KEYBOARD_STUFF, sys_keyboard_stuff);
    syscall_register(DOS64_SYS_KEYBOARD_RAW, sys_keyboard_raw);
    syscall_register(DOS64_SYS_KEYBOARD_EVENTS, sys_keyboard_events);
    syscall_register(DOS64_SYS_KEYBOARD_KEYS, sys_keyboard_keys);
    syscall_register(DOS64_SYS_KEYBOARD_READ, sys_keyboard_read);
    syscall_register(DOS64_SYS_KEYBOARD_TYPEMATIC, sys_keyboard_typematic);
    syscall_register(DOS64_SYS_ACCESS_GET, sys_access_get);
    syscall_register(DOS64_SYS_ACCESS_SET, sys_access_set);
    syscall_register(DOS64_SYS_CONSOLE_ENCODING, sys_console_encoding);
    syscall_register(DOS64_SYS_CONSOLE_ANSI, sys_console_ansi);
    syscall_register(DOS64_SYS_KEYBOARD_INSERT, sys_keyboard_insert);
    syscall_register(DOS64_SYS_KEYBOARD_KEY_SHIFTS, sys_keyboard_key_shifts);
    syscall_register(DOS64_SYS_CONSOLE_OVERLAY, sys_console_overlay);
    syscall_register(DOS64_SYS_KEYBOARD_SECURE, sys_keyboard_secure);
}