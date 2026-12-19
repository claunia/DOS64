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
 * @file con.h
 * @brief The CON device: the keyboard and the text screen as one character device.
 *
 * In cooked mode, the default, output expands tabs, stops while Ctrl+S or Pause is in effect and notices Ctrl+C, and
 * line input has the DOS editing keys. Raw mode passes characters through untouched, as after IOCTL sets raw mode.
 *
 * The screen and the keyboard work in the active code page. Programs that read and write UTF-8, as native ones do
 * unless they ask otherwise (decision D053), go through con_write_text() and get typed characters as UTF-8; the
 * kernel's own text goes to con_write() in the code page.
 */

#ifndef DOS64_KERNEL_CONSOLE_CON_H
#define DOS64_KERNEL_CONSOLE_CON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <dos64/driver.h>

/** Starts CON on the text screen and the keyboard. */
void con_init(void);

/** Switches between raw and cooked mode. */
void con_set_raw(bool raw);
bool con_is_raw(void);

/** The active code page, for showing UTF-8 and giving typed characters as UTF-8. */
void con_set_codepage(uint16_t codepage);

/** Whether the running program reads and writes UTF-8 (true) or code page bytes on CON. */
void con_set_utf8(bool utf8);
bool con_is_utf8(void);

/**
 * Writes what the running program writes to CON: UTF-8 shown in the code page, keeping a sequence cut short for the
 * next write, unless it writes code page bytes.
 */
void con_write_text(const char *data, size_t length);

/** Shows a sequence the last con_write_text() cut short, as code page bytes. */
void con_flush_text(void);

/**
 * Installs the filter of the console's output that ANSI.SYS gives (D126), or with NULL takes it away: without one, ANSI
 * escape sequences are dropped.
 */
void con_set_filter(dos64_console_filter filter);

/** Whether a filter is installed: the console carries out ANSI escape sequences. */
bool con_has_filter(void);

/** Writes code page characters to the screen. In cooked mode tabs are expanded and Ctrl+S, Pause and Ctrl+C are obeyed.
 */
void con_write(const char *data, size_t length);

/** Same as con_write() for a C string. */
void con_print(const char *text);

/**
 * The code page bytes that show UTF-8 text, for the kernel's own text that comes from files, such as CONFIG.SYS's
 * lines: @p out needs room for @p length bytes plus 16 (a letter waiting for its marks). Returns how many.
 */
size_t con_encode_utf8(const char *text, size_t length, char *out);

/** Shows a C string of UTF-8 in the active code page, as con_print() does. */
void con_print_utf8(const char *text);

/** Discards the keys waiting, and what is left of a character given as UTF-8. */
void con_flush_input(void);

/** True when a key is waiting. */
bool con_key_waiting(void);

/** Waits for a key and returns its BIOS key word. */
uint16_t con_read_key(void);

/**
 * Waits for a character, like INT 21h functions 01h, 07h and 08h. Keys without a character return 0, and their scan
 * code on the next call, as on DOS.
 * @param echo Show the character.
 * @param check_break Treat Ctrl+C and Ctrl+Break as a break instead of returning them.
 * @param utf8 Give a character of the code page as its UTF-8, a byte a call.
 * @return The character, or -1 when a break was taken.
 */
int con_read_char(bool echo, bool check_break, bool utf8);

/**
 * Reads a line with the DOS editing keys, like INT 21h function 0Ah, at most @p size - 1 bytes, which are stored with
 * a terminating carriage return (and no zero). The previous line is the template for F1 to F5 and Delete; F6 types
 * Ctrl+Z. The line is edited in the code page, a cell a character, and given in UTF-8 with @p utf8.
 * @return The bytes of the line, without the carriage return, or -1 when Ctrl+C or Ctrl+Break was pressed.
 */
int con_read_line(char *buffer, size_t size, bool utf8);

/**
 * Makes @p text the template of the next line read, as a program that hands INT 21h function 0Ah a buffer holding a
 * line does: given in UTF-8 with @p utf8, it is kept in the code page. A template longer than a line is cut.
 */
void con_set_template(const char *text, size_t length, bool utf8);

/**
 * Takes a Ctrl+C or Ctrl+Break waiting in the type-ahead buffer, if any, like the DOS break check.
 * @return true when there was one.
 */
bool con_check_break(void);

/** Marks a break as seen, for the next con_check_break(): what a Ctrl-C during line input on CON leaves behind. */
void con_stuff_break(void);

/** True when a break waits for con_check_break(), without taking it. */
bool con_break_pending(void);

#endif  // DOS64_KERNEL_CONSOLE_CON_H