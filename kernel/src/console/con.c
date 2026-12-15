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
 * @file con.c
 * @brief The CON device: the keyboard and the text screen as one character device.
 */

#include <base/string.h>

#include "console/con.h"
#include "console/keyboard.h"
#include "console/screen.h"
#include "core/work.h"

#define LINE_MAX 256
#define TAB_SIZE 8

#define CTRL_C 0x03
#define CTRL_S 0x13
#define CTRL_P 0x10

static bool          raw;
static volatile bool break_pending;
static char          template_line[LINE_MAX];
static size_t        template_length;
static int           pending_scan = -1;  ///< Scan code to return after a key without a character.

static void on_break(void) { break_pending = true; }

void con_init(void) { keyboard_on_break(on_break); }

void con_set_raw(bool value) { raw = value; }

bool con_is_raw(void) { return raw; }

/** Waits for the next key word, keeping the screen up to date meanwhile. */
uint16_t con_read_key(void)
{
    uint16_t word;

    screen_flush();

    while(!keyboard_read(&word))
    {
        kernel_wait();
        screen_flush();
    }

    return word;
}

bool con_key_waiting(void)
{
    uint16_t word;

    return keyboard_peek(&word);
}

void con_stuff_break(void) { break_pending = true; }

bool con_break_pending(void) { return break_pending; }

bool con_check_break(void)
{
    uint16_t word;

    if(break_pending)
    {
        break_pending = false;
        keyboard_flush();
        return true;
    }

    if(keyboard_peek(&word) && ((word & 0xFF) == CTRL_C || word == 0x0000))
    {
        keyboard_read(&word);
        return true;
    }

    return false;
}

/** Cooked output pauses while Ctrl+S or Pause is in effect, until another key; Ctrl+C then breaks. */
static bool output_paused(void)
{
    uint16_t word;
    bool     stop = keyboard_shift_flags() & KBD_PAUSED;

    if(keyboard_peek(&word) && (word & 0xFF) == CTRL_S)
    {
        keyboard_read(&word);
        stop = true;
    }

    if(!stop) return false;

    if(keyboard_shift_flags() & KBD_PAUSED)
    {
        screen_flush();

        while(keyboard_shift_flags() & KBD_PAUSED) kernel_wait();

        return false;
    }

    word = con_read_key();

    return (word & 0xFF) == CTRL_C;
}

static void put(char c) { screen_write(&c, 1); }

void con_write(const char *data, size_t length)
{
    if(raw)
    {
        screen_write(data, length);
        return;
    }

    for(size_t i = 0; i < length; i++)
    {
        if(output_paused()) break_pending = true;

        if(data[i] == '\t')
        {
            uint32_t column, row;

            screen_get_cursor(&column, &row);

            do put(' ');
            while(++column % TAB_SIZE);
        }
        else
            put(data[i]);
    }
}

void con_print(const char *text) { con_write(text, base_strlen(text)); }

int con_read_char(bool echo, bool check_break)
{
    if(pending_scan >= 0)
    {
        int scan     = pending_scan;
        pending_scan = -1;
        return scan;
    }

    for(;;)
    {
        if(check_break && con_check_break()) return -1;

        uint16_t word = con_read_key();
        uint8_t  c    = word & 0xFF;

        if(check_break && (c == CTRL_C || word == 0x0000))
        {
            break_pending = false;
            return -1;
        }

        // Keys without a character give 0 now and their scan code next time; the grey keys too.
        if(c == 0 || c == 0xE0)
        {
            if(word == 0x0000) continue;

            pending_scan = word >> 8;
            return 0;
        }

        if(echo) con_write((const char *)&c, 1);

        return c;
    }
}

/** Shows a character the way DOS echoes line input: control characters as ^X, tabs as spaces. */
static void echo_char(char c, uint32_t *width)
{
    uint32_t column, row;

    screen_get_cursor(&column, &row);

    if(c == '\t')
    {
        uint32_t spaces = TAB_SIZE - column % TAB_SIZE;

        for(uint32_t i = 0; i < spaces; i++) put(' ');

        *width = spaces;
    }
    else if((unsigned char)c < ' ')
    {
        put('^');
        put((char)(c + '@'));
        *width = 2;
    }
    else
    {
        put(c);
        *width = 1;
    }
}

int con_read_line(char *buffer, size_t size)
{
    char     line[LINE_MAX];
    uint32_t widths[LINE_MAX];  // Screen cells each character took, for Backspace.
    size_t   length    = 0;
    size_t   from      = 0;  // Position in the template.
    bool     inserting = false;
    size_t   max       = size ? size - 1 : 0;

    if(max >= LINE_MAX) max = LINE_MAX - 1;

    for(;;)
    {
        uint16_t word = con_read_key();
        uint8_t  c    = word & 0xFF;
        uint8_t  scan = word >> 8;

        if(word == 0x0000 || c == CTRL_C)
        {
            break_pending = false;
            con_print("^C\r\n");
            return -1;
        }

        if(c == '\r')
        {
            put('\r');
            break;
        }

        if(c == 0x1B)  // Escape: abandon the line, as DOS does
        {
            con_print("\\\r\n");
            length = 0;
            from   = 0;
            continue;
        }

        if(c == '\b')
        {
            if(length)
            {
                length--;

                for(uint32_t i = 0; i < widths[length]; i++) con_print("\b \b");

                if(from) from--;
            }

            continue;
        }

        // Template editing keys.
        if(c == 0 || c == 0xE0)
        {
            if((scan == 0x3B || scan == 0x4D) && from < template_length && length < max)  // F1, Right
            {
                line[length] = template_line[from++];
                echo_char(line[length], &widths[length]);
                length++;
            }
            else if(scan == 0x3D)  // F3: the rest of the template
                while(from < template_length && length < max)
                {
                    line[length] = template_line[from++];
                    echo_char(line[length], &widths[length]);
                    length++;
                }
            else if(scan == 0x53 && from < template_length)  // Delete: skip a template character
                from++;
            else if(scan == 0x52)  // Insert
                inserting = !inserting;

            continue;
        }

        if(c == CTRL_P || c == CTRL_S) continue;

        if(length >= max) continue;  // DOS beeps here.

        line[length] = (char)c;
        echo_char(line[length], &widths[length]);
        length++;

        if(!inserting && from < template_length) from++;
    }

    base_memcpy(template_line, line, length);
    template_length = length;

    if(size)
    {
        base_memcpy(buffer, line, length);
        buffer[length] = '\r';
    }

    return (int)length;
}