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
 * @file prompt.c
 * @brief The prompt's $ codes, from the values the caller gives.
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <shell/prompt.h>

typedef struct
{
    char  *out;
    size_t size, length;
} output;

static void put(output *o, const char *text, size_t length)
{
    for(size_t i = 0; i < length; i++)
    {
        if(o->length + 1 < o->size) o->out[o->length] = text[i];

        o->length++;
    }
}

static void print(output *o, const char *format, ...)
{
    char    text[300];
    va_list arguments;

    va_start(arguments, format);
    int n = vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);

    if(n > 0) put(o, text, (size_t)n < sizeof(text) ? (size_t)n : sizeof(text) - 1);
}

static void put_lower(output *o, const char *text)
{
    for(; *text; text++)
    {
        char c = (char)tolower((unsigned char)*text);

        put(o, &c, 1);
    }
}

size_t shell_prompt_format(const char *prompt, const shell_prompt_values *v, char *out, size_t size)
{
    static const char *const days[]   = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char *const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                         "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    output                   o        = {out, size, 0};
    const char              *cwd      = v->directory ? v->directory : "";

    for(const char *p = prompt; *p; p++)
    {
        if(*p != '$' || !p[1])
        {
            put(&o, p, 1);
            continue;
        }

        char code = *++p;

        switch(code)
        {
            case 'P':
                print(&o, "%s", cwd);
                break;
            case 'p':
                put_lower(&o, cwd);
                break;
            case 'n':
            case 'N':
                print(&o, "%c", 'A' + v->drive);
                break;
            case 'g':
            case 'G':
                put(&o, ">", 1);
                break;
            case 'l':
            case 'L':
                put(&o, "<", 1);
                break;
            case 'b':
            case 'B':
                put(&o, "|", 1);
                break;
            case 'q':
            case 'Q':
                put(&o, "=", 1);
                break;
            case 'c':
            case 'C':
                put(&o, "(", 1);
                break;
            case 'f':
            case 'F':
                put(&o, ")", 1);
                break;
            case 's':
            case 'S':
                put(&o, " ", 1);
                break;
            case '$':
                put(&o, "$", 1);
                break;
            case '_':
                put(&o, "\n", 1);
                break;
            case 'e':
            case 'E':
                put(&o, "\x1B", 1);
                break;
            case 'h':
            case 'H':
                put(&o, "\b \b", 3);
                break;
            case 'd':
                print(&o, "%s %s", days[v->weekday % 7], v->short_date ? v->short_date : "");
                break;
            case 'D':
                print(&o, "%s  %s %u, %u", days[v->weekday % 7], months[(v->month + 11) % 12], v->day, v->year);
                break;
            case 'J':
            case 'j':
                print(&o, "%04u-%02u-%02u", v->year, v->month, v->day);
                break;
            case 't':
                print(&o, "%02u:%02u:%02u", v->hour, v->minute, v->second);
                break;
            case 'T':
                print(&o, "%2u:%02u:%02u%c", v->hour % 12 ? v->hour % 12 : 12, v->minute, v->second,
                      v->hour < 12 ? 'a' : 'p');
                break;
            case 'm':
                print(&o, "%02u:%02u", v->hour, v->minute);
                break;
            case 'M':
                print(&o, "%u:%02u%c", v->hour % 12 ? v->hour % 12 : 12, v->minute, v->hour < 12 ? 'a' : 'p');
                break;
            case 'r':
            case 'R':
                print(&o, "%d", v->exit_code);
                break;
            case 'u':
            case 'U':
                print(&o, "%s", v->user ? v->user : "");
                break;
            case 'v':
            case 'V':
                print(&o, "%u.%02u", v->version >> 8, v->version & 0xFF);
                break;
            case 'W':
            case 'w':
            {
                // The root and the first level as they are; deeper, the first level and the last.
                const char *first = strlen(cwd) > 3 ? strchr(cwd + 3, '\\') : NULL, *last = strrchr(cwd, '\\');

                if(first && last != first)
                    print(&o, "%.*s\\...%s", (int)(first - cwd), cwd, last);
                else
                    print(&o, "%s", cwd);
                break;
            }
            case 'x':
            case 'X':
                // $xd: and $Xd: a drive's directory, lower case or as it is.
                if(isalpha((unsigned char)p[1]) && p[2] == ':')
                {
                    char other[300] = "";

                    if(v->directory_of)
                        v->directory_of(v->context, toupper((unsigned char)p[1]) - 'A', other, sizeof(other));

                    if(code == 'x')
                        put_lower(&o, other);
                    else
                        print(&o, "%s", other);

                    p += 2;
                }
                break;
            case 'z':
            case 'Z':
                print(&o, "%d", v->level);
                break;
            case '+':
                for(int i = v->stack_depth; i > 0; i--) put(&o, "+", 1);
                break;
            case 'i':
            case 'I':
                break;
            default:
                put(&o, p - 1, 2);
                break;
        }
    }

    if(size) out[o.length < size ? o.length : size - 1] = 0;

    return o.length < size ? o.length : size ? size - 1 : 0;
}