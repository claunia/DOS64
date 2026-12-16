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
 * @file alias.c
 * @brief 4DOS alias parameters: an alias's value with the arguments it was given put in.
 */

#include <ctype.h>
#include <string.h>

#include <shell/alias.h>

typedef struct
{
    char  *out;
    size_t size, used;
    bool   fits;
} writer;

static void put(writer *w, const char *text, size_t length)
{
    if(w->used + length >= w->size)
    {
        w->fits = false;
        length  = w->size > w->used + 1 ? w->size - w->used - 1 : 0;
    }

    memcpy(w->out + w->used, text, length);
    w->used += length;
    w->out[w->used] = '\0';
}

/** Splits @p arguments at blanks outside quotes: where each starts and how long it is. */
static unsigned split(const char *arguments, const char **starts, size_t *lengths)
{
    unsigned count = 0;

    for(const char *p = arguments; *p && count < SHELL_ALIAS_PARAMETERS;)
    {
        while(*p == ' ' || *p == '\t') p++;

        if(!*p) break;

        const char *start = p;
        char        quote = 0;

        while(*p && (quote || (*p != ' ' && *p != '\t')))
        {
            if(quote && *p == quote)
                quote = 0;
            else if(!quote && (*p == '"' || *p == '`'))
                quote = *p;

            p++;
        }

        starts[count]  = start;
        lengths[count] = (size_t)(p - start);
        count++;
    }

    return count;
}

/** The arguments from @p first on, as they were written, blanks between them kept. */
static void put_from(writer *w, const char *const *starts, const size_t *lengths, unsigned count, unsigned first)
{
    if(first < 1) first = 1;

    if(first > count) return;

    const char *from = starts[first - 1];
    const char *to   = starts[count - 1] + lengths[count - 1];

    put(w, from, (size_t)(to - from));
}

shell_status shell_alias_arguments(const char *name, const char *value, const char *arguments, char *out, size_t size)
{
    const char *starts[SHELL_ALIAS_PARAMETERS];
    size_t      lengths[SHELL_ALIAS_PARAMETERS];
    unsigned    count = split(arguments, starts, lengths);
    writer      w     = {out, size, 0, size > 0};
    bool        named = false;

    if(!size) return SHELL_TOO_COMPLEX;

    out[0] = '\0';

    for(const char *p = value; *p;)
    {
        if(p[0] == '%' && p[1] == '%')
        {
            put(&w, p, 2);
            p += 2;
            continue;
        }

        if(p[0] == '%' && p[1] == '&')
        {
            put_from(&w, starts, lengths, count, 1);
            named = true;
            p += 2;
            continue;
        }

        if(p[0] == '%' && isdigit((unsigned char)p[1]))
        {
            unsigned n = 0;

            for(p++; isdigit((unsigned char)*p) && n < SHELL_ALIAS_PARAMETERS * 10; p++)
                n = n * 10 + (unsigned)(*p - '0');

            named = true;

            // %n&: the arguments from the nth on.
            if(*p == '&')
            {
                put_from(&w, starts, lengths, count, n);
                p++;
            }
            else if(n == 0)
                put(&w, name, strlen(name));
            else if(n <= count)
                put(&w, starts[n - 1], lengths[n - 1]);

            continue;
        }

        put(&w, p, 1);
        p++;
    }

    // A value that names no parameter takes the arguments after it.
    if(!named && count)
    {
        put(&w, " ", 1);
        put_from(&w, starts, lengths, count, 1);
    }

    return w.fits ? SHELL_OK : SHELL_TOO_COMPLEX;
}