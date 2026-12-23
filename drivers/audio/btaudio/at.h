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
 * @file at.h
 * @brief AT commands as the hands-free and headset profiles carry them over RFCOMM (D383): command lines put together
 * from the bytes that come, taken apart into their name, kind and arguments, and the gateway's answers built.
 *
 * Written from ITU-T V.250's syntax as the Headset profile 1.2 and the Hands-Free profile 1.8 use it: a command line
 * starts with "AT" and ends with a carriage return; an extended command is "+NAME" with "=" and its arguments, "?" to
 * read it, or "=?" to ask what it takes; a basic one, such as "A" or "D", is a letter and what follows. Answers are
 * framed by carriage return and line feed. Nothing here allocates or waits.
 */

#ifndef DOS64_DRIVERS_AUDIO_BTAUDIO_AT_H
#define DOS64_DRIVERS_AUDIO_BTAUDIO_AT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define AT_LINE_MAX 255  ///< The longest command line kept; a longer one is dropped whole.
#define AT_NAME_MAX 15

/// What a command line is.
#define AT_ACTION 0  ///< "AT+NAME" or a basic command: do it.
#define AT_SET    1  ///< "AT+NAME=arguments".
#define AT_READ   2  ///< "AT+NAME?".
#define AT_TEST   3  ///< "AT+NAME=?".

    /** Command lines put together from the bytes that come. */
    typedef struct
    {
        char   line[AT_LINE_MAX + 1];
        size_t length;
        bool   dropping;  ///< The line is too long: dropped up to its carriage return.
    } at_reader;

    /** A command line taken apart. */
    typedef struct
    {
        char        name[AT_NAME_MAX + 1];  ///< "+CKPD", "+VGS", or a basic command's letter ("A", "D"), upper case.
        int         kind;                   ///< AT_*.
        const char *arguments;              ///< After "=", or what follows a basic command's letter; "" for none.
    } at_command;

    typedef void (*at_line_function)(void *context, const char *line);

    void at_reader_init(at_reader *r);

    /** Takes @p length bytes, calling @p function with each command line they end, without its carriage return. */
    void at_feed(at_reader *r, const uint8_t *data, size_t length, at_line_function function, void *context);

    /** Takes a command line apart: false when it is no AT command. @p out's arguments point into @p line. */
    bool at_parse(const char *line, at_command *out);

    /**
     * The @p index th of a command's arguments, separated by commas, as a decimal number: false when there is no such
     * argument or it is no number.
     */
    bool at_number(const char *arguments, int index, long *value);

    /** Builds an answer, @p text between carriage return and line feed pairs, in @p out: its length, 0 when too long.
     */
    size_t at_answer(char *out, size_t room, const char *text);

    /** As at_answer(), for "<name>=<value>" (an unsolicited result such as "+VGS=7"). */
    size_t at_answer_number(char *out, size_t room, const char *name, long value);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_AUDIO_BTAUDIO_AT_H