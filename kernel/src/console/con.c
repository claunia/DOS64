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

#include <nls/console.h>

#include "console/con.h"
#include "console/keyboard.h"
#include "console/screen.h"
#include "core/work.h"

#define LINE_MAX 256
#define TAB_SIZE 8

#define CTRL_C 0x03
#define CTRL_S 0x13
#define CTRL_P 0x10
#define ESC    0x1B

static bool          raw;
static volatile bool break_pending;
static char          template_line[LINE_MAX];
static size_t        template_length;
static int           pending_scan = -1;  ///< Scan code to return after a key without a character.

static const nls_codepage *codepage;                       ///< The active code page, NULL for 437 before NLS starts.
static bool                program_utf8 = true;            ///< The running program reads and writes UTF-8.
static nls_utf8_stream     output;                         ///< A UTF-8 sequence that the last write cut short.
static char                typed[NLS_CONSOLE_DECODE_MAX];  ///< A typed character's UTF-8, for the next reads.
static size_t              typed_count, typed_at;

static void on_break(void) { break_pending = true; }

void con_init(void) { keyboard_on_break(on_break); }

void con_set_raw(bool value) { raw = value; }

static const nls_codepage *active_codepage(void)
{
    if(!codepage) codepage = nls_codepage_find(437);

    return codepage;
}

void con_set_codepage(uint16_t number)
{
    con_flush_text();

    const nls_codepage *found = nls_codepage_find(number);

    codepage = found ? found : nls_codepage_find(437);
}

void con_set_utf8(bool utf8)
{
    if(utf8 == program_utf8) return;

    con_flush_text();
    program_utf8 = utf8;
    typed_count = typed_at = 0;
}

bool con_is_utf8(void) { return program_utf8; }

bool con_is_raw(void) { return raw; }

/** Waits for the next key word, keeping the screen up to date meanwhile. */
uint16_t con_read_key(void)
{
    uint16_t word;

    // Asking for a key, as the first prompt does, needs what is asked seen (D271).
    screen_logo_hide();

    con_flush_text();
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

    return typed_at < typed_count || keyboard_peek(&word);
}

void con_flush_input(void)
{
    typed_count = typed_at = 0;
    keyboard_flush();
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

/** Cooked output pauses while Ctrl+S or Pause is in effect, until another key; Ctrl+C, then or at once, breaks. */
static bool output_paused(void)
{
    uint16_t word;
    bool     stop = keyboard_shift_flags() & KBD_PAUSED;

    if(keyboard_peek(&word) && (word & 0xFF) == CTRL_S)
    {
        keyboard_read(&word);
        stop = true;
    }
    else if(keyboard_peek(&word) && ((word & 0xFF) == CTRL_C || word == 0x0000))
    {
        // As on DOS, cooked output notices a Ctrl-C waiting, even with BREAK=OFF.
        keyboard_read(&word);
        return true;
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

/** Shows a character: in cooked mode, a tab moves to the next tab stop. */
static void show(char c)
{
    if(!raw && c == '\t')
    {
        uint32_t column, row;

        screen_get_cursor(&column, &row);

        do put(' ');
        while(++column % TAB_SIZE);
    }
    else
        put(c);
}

static dos64_console_filter filter;  ///< ANSI.SYS's, when it is loaded.

/// Where the console is in an ANSI escape sequence it drops.
static enum
{
    SKIP_TEXT,
    SKIP_ESCAPE,
    SKIP_SEQUENCE,
    SKIP_STRING,
} skipping;

void con_set_filter(dos64_console_filter value)
{
    filter   = value;
    skipping = SKIP_TEXT;
}

bool con_has_filter(void) { return filter != NULL; }

/**
 * Without ANSI.SYS the console reads ANSI escape sequences, ESC [ then parameters to a final byte, and drops them, so
 * that they do not show as text (D126). An ESC that starts no sequence shows, with the byte after it. Control
 * characters act even within a sequence, as on terminals; a key reassignment's quoted strings are passed over.
 */
static size_t skip_escapes(uint8_t byte, uint8_t shown[3])
{
    switch(skipping)
    {
        case SKIP_TEXT:
            if(byte == ESC)
            {
                skipping = SKIP_ESCAPE;
                return 0;
            }

            shown[0] = byte;
            return 1;
        case SKIP_ESCAPE:
            if(byte == '[')
            {
                skipping = SKIP_SEQUENCE;
                return 0;
            }

            shown[0] = ESC;

            if(byte == ESC) return 1;

            skipping = SKIP_TEXT;
            shown[1] = byte;
            return 2;
        case SKIP_STRING:
            if(byte == '"') skipping = SKIP_SEQUENCE;

            return 0;
        default:
            break;
    }

    if(byte == '"')
        skipping = SKIP_STRING;
    else if(byte >= 0x40 && byte <= 0x7E)
        skipping = SKIP_TEXT;
    else if(byte == ESC)
        skipping = SKIP_ESCAPE;
    else if(byte < 0x20)
    {
        shown[0] = byte;
        return 1;
    }
    else if(byte >= 0x7F)
        skipping = SKIP_TEXT;

    return 0;
}

void con_write(const char *data, size_t length)
{
    // Raw output with nothing to filter goes to the screen at once.
    if(raw && !filter && skipping == SKIP_TEXT && !base_memchr(data, ESC, length))
    {
        screen_write(data, length);
        return;
    }

    for(size_t i = 0; i < length; i++)
    {
        // A break drops the rest, as on DOS.
        if(!raw && output_paused())
        {
            break_pending = true;
            return;
        }

        uint8_t shown[3];
        size_t  count = filter ? filter((uint8_t)data[i], shown) : skip_escapes((uint8_t)data[i], shown);

        for(size_t k = 0; k < count && k < 3; k++) show((char)shown[k]);
    }
}

void con_print(const char *text) { con_write(text, base_strlen(text)); }

size_t con_encode_utf8(const char *text, size_t length, char *out)
{
    nls_utf8_stream stream = {.count = 0};
    size_t          n      = nls_console_encode(active_codepage(), NULL, &stream, text, length, (uint8_t *)out);

    return n + nls_console_flush(active_codepage(), NULL, &stream, (uint8_t *)out + n);
}

void con_print_utf8(const char *text)
{
    char   shown[256 + 16];
    size_t length = base_strlen(text);

    while(length)
    {
        // Pieces end where a character starts.
        size_t part = length < 256 ? length : 256;

        while(part < length && part && ((uint8_t)text[part] & 0xC0) == 0x80) part--;

        if(!part) part = length < 256 ? length : 256;

        con_write(shown, con_encode_utf8(text, part, shown));
        text += part;
        length -= part;
    }
}

void con_write_text(const char *data, size_t length)
{
    if(!program_utf8)
    {
        con_write(data, length);
        return;
    }

    uint8_t shown[256 + sizeof(output.bytes)];

    while(length)
    {
        size_t part = length < 256 ? length : 256;
        size_t n    = nls_console_encode(active_codepage(), NULL, &output, data, part, shown);

        con_write((const char *)shown, n);
        data += part;
        length -= part;
    }
}

void con_flush_text(void)
{
    uint8_t rest[sizeof(output.bytes)];
    size_t  n = nls_console_flush(active_codepage(), NULL, &output, rest);

    if(n) con_write((const char *)rest, n);
}

/** The keyboard gives the grey keys' scan codes with E0h: the cursor and editing keys, alone and with Ctrl. */
static bool grey_key(uint8_t scan)
{
    return (scan >= 0x47 && scan <= 0x53 && scan != 0x4A && scan != 0x4C && scan != 0x4E) ||
           (scan >= 0x73 && scan <= 0x77) || scan == 0x84 || scan == 0x8D || (scan >= 0x91 && scan <= 0x93);
}

int con_read_char(bool echo, bool check_break, bool utf8)
{
    if(utf8 && typed_at < typed_count) return (uint8_t)typed[typed_at++];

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
        if(c == 0 || (c == 0xE0 && grey_key(word >> 8)))
        {
            if(word == 0x0000) continue;

            pending_scan = word >> 8;
            return 0;
        }

        if(echo) con_write((const char *)&c, 1);

        // A character of the code page is given as its UTF-8, a byte at a time; a lead byte with its trail byte.
        if(utf8 && c >= 0x80)
        {
            if(nls_is_lead_byte(active_codepage(), c))
            {
                uint8_t trail = con_read_key() & 0xFF;

                if(echo) con_write((const char *)&trail, 1);

                typed_count = nls_console_decode_pair(active_codepage(), NULL, c, trail, typed);
            }
            else
                typed_count = nls_console_decode(active_codepage(), c, typed);

            typed_at = 1;
            return (uint8_t)typed[0];
        }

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

/** Bytes of the character at @p at of a line in the code page: 2 for a lead byte and its trail byte, else 1. */
static size_t char_size(const char *line, size_t length, size_t at)
{ return nls_is_lead_byte(active_codepage(), (uint8_t)line[at]) && at + 1 < length ? 2 : 1; }

/** Where the last character of a line in the code page starts. */
static size_t last_char(const char *line, size_t length)
{
    size_t at = 0, last = 0;

    while(at < length)
    {
        last = at;
        at += char_size(line, length, at);
    }

    return last;
}

/** Bytes a code page character of @p size bytes takes in the line given: its UTF-8 for a program that reads UTF-8. */
static size_t cost(const char *character, size_t size, bool utf8)
{
    char bytes[NLS_CONSOLE_DECODE_MAX];

    if(!utf8) return size;

    return size == 2
               ? nls_console_decode_pair(active_codepage(), NULL, (uint8_t)character[0], (uint8_t)character[1], bytes)
               : nls_console_decode(active_codepage(), (uint8_t)character[0], bytes);
}

void con_set_template(const char *text, size_t length, bool utf8)
{
    char coded[LINE_MAX * 4 + 16];

    if(length > LINE_MAX * 4) length = LINE_MAX * 4;

    // A code page takes a character in no more bytes than UTF-8 does.
    if(utf8)
        length = con_encode_utf8(text, length, coded);
    else
        base_memcpy(coded, text, length);

    template_length = length < LINE_MAX ? length : LINE_MAX;
    base_memcpy(template_line, coded, template_length);
}

int con_read_line(char *buffer, size_t size, bool utf8)
{
    char     line[LINE_MAX];
    uint32_t widths[LINE_MAX];  // Screen cells each byte took, for Backspace.
    size_t   length    = 0;
    size_t   bytes     = 0;  // What the line takes in the buffer.
    size_t   from      = 0;  // Position in the template.
    bool     inserting = false;
    size_t   max       = size ? size - 1 : 0;

    // The line is edited in the code page, a character of one or two bytes at a time, and given as UTF-8 at the end
    // when asked.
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
            length = bytes = 0;
            from           = 0;
            continue;
        }

        if(c == '\b')
        {
            if(length)
            {
                // A character of two bytes goes as a whole, both its cells.
                size_t start = last_char(line, length);

                bytes -= cost(line + start, length - start, utf8);

                for(size_t k = start; k < length; k++)
                    for(uint32_t i = 0; i < widths[k]; i++) con_print("\b \b");

                from   = from > length - start ? from - (length - start) : 0;
                length = start;
            }

            continue;
        }

        // Template editing keys.
        if(c == 0 || (c == 0xE0 && grey_key(scan)))
        {
            bool   one  = (scan == 0x3B || scan == 0x4D) && from < template_length;  // F1, Right
            bool   rest = scan == 0x3D;                                              // F3: the rest of the template
            size_t step, n;

            if(one || rest)
                while(from < template_length &&
                      length + (n = char_size(template_line, template_length, from)) < LINE_MAX &&
                      bytes + (step = cost(template_line + from, n, utf8)) <= max)
                {
                    for(size_t k = 0; k < n; k++)
                    {
                        line[length] = template_line[from++];
                        echo_char(line[length], &widths[length]);
                        length++;
                    }

                    bytes += step;

                    if(one) break;
                }
            else if(scan == 0x53 && from < template_length)  // Delete: skip a template character
                from += char_size(template_line, template_length, from);
            else if(scan == 0x52)  // Insert
                inserting = !inserting;
            else if(scan == 0x3C || scan == 0x3E)  // F2, F4: copy or skip the template up to the key typed next
            {
                uint8_t to    = (uint8_t)(con_read_key() & 0xFF);
                size_t  found = from < template_length ? from + char_size(template_line, template_length, from) : from;

                while(found < template_length && (uint8_t)template_line[found] != to)
                    found += char_size(template_line, template_length, found);

                if(found >= template_length || !to) continue;

                if(scan == 0x3E)
                    from = found;
                else
                    while(from < found && length + (n = char_size(template_line, template_length, from)) < LINE_MAX &&
                          bytes + (step = cost(template_line + from, n, utf8)) <= max)
                    {
                        for(size_t k = 0; k < n; k++)
                        {
                            line[length] = template_line[from++];
                            echo_char(line[length], &widths[length]);
                            length++;
                        }

                        bytes += step;
                    }
            }
            else if(scan == 0x3F)  // F5: the line so far becomes the template, and is typed again
            {
                con_print("@\r\n");
                base_memcpy(template_line, line, length);
                template_length = length;
                length = bytes = from = 0;
            }
            else if(scan == 0x40 && length + 1 < LINE_MAX && bytes + 1 <= max)  // F6: Ctrl+Z, the end of a file
            {
                line[length] = 0x1A;
                echo_char(line[length], &widths[length]);
                length++;
                bytes++;
            }

            continue;
        }

        if(c == CTRL_P || c == CTRL_S) continue;

        // A lead byte of a double-byte code page and the key after it, its trail byte, are one character.
        char   typed_char[2] = {(char)c, 0};
        size_t n             = 1;

        if(nls_is_lead_byte(active_codepage(), c))
        {
            typed_char[1] = (char)(con_read_key() & 0xFF);
            n             = 2;
        }

        size_t step = cost(typed_char, n, utf8);

        if(length + n >= LINE_MAX || bytes + step > max) continue;  // DOS beeps here.

        for(size_t k = 0; k < n; k++)
        {
            line[length] = typed_char[k];
            echo_char(line[length], &widths[length]);
            length++;
        }

        bytes += step;

        if(!inserting && from < template_length) from += char_size(template_line, template_length, from);
    }

    base_memcpy(template_line, line, length);
    template_length = length;

    if(!size) return 0;

    size_t n = 0;

    for(size_t i = 0; i < length;)
    {
        size_t step = char_size(line, length, i);

        if(!utf8)
            for(size_t k = 0; k < step; k++) buffer[n++] = line[i + k];
        else if(step == 2)
            n += nls_console_decode_pair(active_codepage(), NULL, (uint8_t)line[i], (uint8_t)line[i + 1], buffer + n);
        else
            n += nls_console_decode(active_codepage(), (uint8_t)line[i], buffer + n);

        i += step;
    }

    buffer[n] = '\r';

    return (int)n;
}