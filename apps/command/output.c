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
 * @file output.c
 * @brief COMMAND.COM's output: formatted, with LF made CR LF, to standard output or error.
 */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "command.h"

static void write_converted(int handle, const char *text, size_t length)
{
    size_t start = 0;

    for(size_t i = 0; i < length; i++)
        if(text[i] == '\n' && (i == 0 || text[i - 1] != '\r'))
        {
            if(i > start) dos64_write(handle, text + start, i - start);

            dos64_write(handle, "\r\n", 2);
            start = i + 1;
        }

    if(length > start) dos64_write(handle, text + start, length - start);
}

void out_write(const char *text, size_t length) { write_converted(1, text, length); }

void write_text(int handle, const char *text, size_t length) { write_converted(handle, text, length); }

static void print(int handle, const char *format, va_list arguments)
{
    char text[LINE_MAX_BYTES];
    int  n = vsnprintf(text, sizeof(text), format, arguments);

    if(n > 0) write_converted(handle, text, (size_t)n < sizeof(text) ? (size_t)n : sizeof(text) - 1);
}

void out_print(const char *format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    print(1, format, arguments);
    va_end(arguments);
}

void err_print(const char *format, ...)
{
    va_list arguments;
    char    text[LINE_MAX_BYTES];

    va_start(arguments, format);
    vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);

    // A command ended by Abort says nothing more, as DOS's did.
    if(shell.aborted) return;

    // An error, for ON ERROR; ON ERROR without MSG keeps its message, which LOG /E still records.
    shell.error_raised = true;

    if(shell.error_log_on)
    {
        char line[LINE_MAX_BYTES];

        snprintf(line, sizeof(line), "%.*s", (int)strcspn(text, "\n"), text);
        log_write(false, line);
    }

    if(!batch_errors_quiet()) write_converted(2, text, strlen(text));
}