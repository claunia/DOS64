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
 * @file expand.c
 * @brief Variable expansion in 4DOS commands: environment variables, batch parameters, internal variables and
 * functions.
 */

#include <stdio.h>
#include <string.h>

#include <shell/expand.h>

#define VALUE_MAX 4096
#define MAX_DEPTH 16  ///< Of functions within functions' arguments.

typedef struct
{
    char  *out;
    size_t size;
    size_t used;
    bool   full;
} output;

static void put(output *o, const char *text, size_t length)
{
    if(o->used + length >= o->size)
    {
        o->full = true;
        length  = o->used < o->size ? o->size - o->used - 1 : 0;
    }

    memcpy(o->out + o->used, text, length);
    o->used += length;
    o->out[o->used] = '\0';
}

static bool is_name(char c)
{ return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '$'; }

static shell_status expand(const char *text, size_t length, const shell_syntax *syntax, const shell_values *values,
                           output *o, int depth);

/** Parameters from @p first on, separated by blanks. */
static void parameters_from(const shell_values *values, unsigned first, output *o)
{
    char value[VALUE_MAX];

    for(unsigned n = first; values->parameter && values->parameter(values->context, n, value, sizeof(value)); n++)
    {
        if(n > first) put(o, " ", 1);

        put(o, value, strlen(value));
    }
}

/** Expands the variable after a %, at @p *at, which points past the %. */
static shell_status variable(const char *text, size_t length, size_t *at, const shell_syntax *syntax,
                             const shell_values *values, output *o, int depth)
{
    char   value[VALUE_MAX];
    size_t i = *at;

    if(i == length)
    {
        put(o, "%", 1);
        return SHELL_OK;
    }

    char c = text[i];

    if(c == '%')
    {
        put(o, "%", 1);
        *at = i + 1;
        return SHELL_OK;
    }

    // %n, %n& and %&: batch parameters.
    if(c >= '0' && c <= '9')
    {
        unsigned n = (unsigned)(c - '0');

        if(i + 1 < length && text[i + 1] == syntax->parameter)
        {
            parameters_from(values, n, o);
            *at = i + 2;
        }
        else
        {
            if(values->parameter && values->parameter(values->context, n, value, sizeof(value)))
                put(o, value, strlen(value));

            *at = i + 1;
        }

        return SHELL_OK;
    }

    if(c == syntax->parameter || c == '$')
    {
        parameters_from(values, 1, o);
        *at = i + 1;
        return SHELL_OK;
    }

    // %?: the exit code of the last program, and %?? why it ended, internal variables to the shell.
    if(c == '?')
    {
        size_t marks = i + 1 < length && text[i + 1] == '?' ? 2 : 1;

        if(values->internal && values->internal(values->context, "??", marks, value, sizeof(value)))
            put(o, value, strlen(value));

        *at = i + marks;
        return SHELL_OK;
    }

    // %_?: the exit code of the last internal command; the name is given with its _, unlike other internals.
    if(c == '_' && i + 1 < length && text[i + 1] == '?')
    {
        if(values->internal && values->internal(values->context, "_?", 2, value, sizeof(value)))
            put(o, value, strlen(value));

        *at = i + 2;
        return SHELL_OK;
    }

    // %= and %+: the escape character and the command separator, whatever they are.
    if(c == '=' || c == '+')
    {
        char character = c == '=' ? syntax->escape : syntax->separator;

        put(o, &character, 1);
        *at = i + 1;
        return SHELL_OK;
    }

    if(c == '#')
    {
        unsigned count = values->parameter_count ? values->parameter_count(values->context) : 0;
        int      n     = snprintf(value, sizeof(value), "%u", count);

        put(o, value, (size_t)n);
        *at = i + 1;
        return SHELL_OK;
    }

    // %@name[arguments]: a function, its arguments expanded first.
    if(c == '@')
    {
        size_t name = i + 1, end = name;

        while(end < length && is_name(text[end])) end++;

        if(end == length || text[end] != '[' || end == name)
        {
            put(o, "%@", 2);
            *at = i + 1;
            return SHELL_OK;
        }

        // The matching ], counting the brackets of functions within.
        size_t close = end + 1;
        int    open  = 1;

        while(close < length)
        {
            if(text[close] == '[')
                open++;
            else if(text[close] == ']' && --open == 0)
                break;

            close++;
        }

        if(close == length) return SHELL_UNBALANCED;
        if(depth == MAX_DEPTH) return SHELL_TOO_COMPLEX;

        char   arguments[VALUE_MAX];
        output inner = {arguments, sizeof(arguments), 0, false};

        arguments[0] = '\0';

        shell_status status = expand(text + end + 1, close - end - 1, syntax, values, &inner, depth + 1);

        if(status != SHELL_OK) return status;
        if(inner.full) return SHELL_TOO_COMPLEX;

        value[0] = '\0';

        if(values->function)
            values->function(values->context, text + name, end - name, arguments, value, sizeof(value));

        put(o, value, strlen(value));
        *at = close + 1;
        return SHELL_OK;
    }

    // %[name]: a name with its ends marked.
    size_t name = i, end;

    if(c == '[')
    {
        name = i + 1;
        end  = name;

        while(end < length && text[end] != ']') end++;

        if(end == length) return SHELL_UNBALANCED;

        *at = end + 1;
    }
    else
    {
        end = name;

        while(end < length && is_name(text[end])) end++;

        if(end == name)
        {
            // A % before nothing that names a variable stays.
            put(o, "%", 1);
            return SHELL_OK;
        }

        // A one-letter variable takes its letter alone, whatever follows it.
        value[0] = '\0';

        if(values->single && text[name] != '_' && values->single(values->context, text[name], value, sizeof(value)))
        {
            put(o, value, strlen(value));
            *at = name + 1 < length && text[name + 1] == '%' && end == name + 1 ? name + 2 : name + 1;
            return SHELL_OK;
        }

        // The closing % is optional.
        *at = end < length && text[end] == '%' ? end + 1 : end;
    }

    bool known;

    value[0] = '\0';

    if(text[name] == '_' && end > name + 1)
        known = values->internal &&
                values->internal(values->context, text + name + 1, end - name - 1, value, sizeof(value));
    else
        known = values->variable && values->variable(values->context, text + name, end - name, value, sizeof(value));

    if(!known) return SHELL_OK;

    // An environment variable's value is expanded in turn: nested expansion.
    if(!values->flat && text[name] != '_' && strchr(value, '%'))
    {
        if(depth == MAX_DEPTH) return SHELL_TOO_COMPLEX;

        return expand(value, strlen(value), syntax, values, o, depth + 1);
    }

    put(o, value, strlen(value));

    return SHELL_OK;
}

static shell_status expand(const char *text, size_t length, const shell_syntax *syntax, const shell_values *values,
                           output *o, int depth)
{
    size_t at = 0;

    while(at < length)
    {
        char c = text[at];

        // The escape character keeps the next one as it is, itself included.
        if(c == syntax->escape && at + 1 < length)
        {
            put(o, text + at, 2);
            at += 2;
            continue;
        }

        // Back quotes keep what they hold from expansion.
        if(c == '`' && !syntax->no_quotes)
        {
            size_t close = at + 1;

            while(close < length && text[close] != '`') close++;

            size_t end = close < length ? close + 1 : close;

            put(o, text + at, end - at);
            at = end;
            continue;
        }

        if(c == '%')
        {
            at++;

            shell_status status = variable(text, length, &at, syntax, values, o, depth);

            if(status != SHELL_OK) return status;

            continue;
        }

        put(o, &c, 1);
        at++;
    }

    return SHELL_OK;
}

shell_status shell_expand(const char *text, size_t length, const shell_syntax *syntax, const shell_values *values,
                          char *out, size_t size)
{
    output o = {out, size, 0, false};

    if(!size) return SHELL_TOO_COMPLEX;

    out[0] = '\0';

    shell_status status = expand(text, length, syntax, values, &o, 0);

    return status == SHELL_OK && o.full ? SHELL_TOO_COMPLEX : status;
}