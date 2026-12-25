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
 * @file select.c
 * @brief 4DOS file selection: wildcards and attribute selection.
 */

#include <ctype.h>
#include <string.h>

#include <nls/codepage.h>
#include <shell/select.h>

/** Decodes the character at @p *text and moves past it; a byte that starts no UTF-8 character is one by itself. */
static uint32_t next(const char **text)
{
    uint32_t c;
    size_t   used = nls_utf8_decode(*text, 4, &c);

    if(!used)
    {
        c    = (unsigned char)**text;
        used = 1;
    }

    *text += used;

    return c;
}

/** A character's upper case, so that names match without regard to case in any script DOS64 knows (D052). */
static uint32_t fold(uint32_t c) { return nls_unicode_upper(c); }

/** Matches the bracket set at @p pattern (after its [) against @p c; @p end receives what follows the ]. */
static bool in_set(const char *pattern, uint32_t c, const char **end)
{
    bool     negate = *pattern == '!';
    bool     found  = false;
    uint32_t x      = fold(c);

    if(negate) pattern++;

    while(*pattern && *pattern != ']')
    {
        if(*pattern == '?')
        {
            found = true;
            pattern++;
            continue;
        }

        uint32_t low = fold(next(&pattern));

        if(pattern[0] == '-' && pattern[1] && pattern[1] != ']')
        {
            pattern++;

            uint32_t high = fold(next(&pattern));

            if(x >= low && x <= high) found = true;
        }
        else if(low == x)
            found = true;
    }

    *end = *pattern ? pattern + 1 : pattern;

    return found != negate;
}

static bool match(const char *pattern, const char *name, int depth)
{
    if(depth > 64) return false;

    for(;;)
    {
        switch(*pattern)
        {
            case '\0':
                return !*name;
            case '*':
                while(*pattern == '*') pattern++;

                if(!*pattern) return true;

                for(const char *at = name;;)
                {
                    if(match(pattern, at, depth + 1)) return true;
                    if(!*at) return false;

                    next(&at);
                }
            case '?':
                // An extra ? matches nothing at the end of a name part.
                if(*name && *name != '.') next(&name);

                pattern++;
                break;
            case '[':
            {
                const char *end;

                // [] matches the end of the name.
                if(pattern[1] == ']')
                {
                    if(*name) return false;

                    pattern += 2;
                    break;
                }

                if(!*name || !in_set(pattern + 1, next(&name), &end)) return false;

                pattern = end;
                break;
            }
            default:
                if(!*name || fold(next(&pattern)) != fold(next(&name))) return false;

                break;
        }
    }
}

bool shell_wildcard(const char *pattern, const char *name)
{
    if(match(pattern, name, 0)) return true;

    // A name without an extension matches as if it ended with a dot: *.* and *. find it.
    if(strchr(name, '.') || !strchr(pattern, '.')) return false;

    char   dotted[1024];
    size_t length = strlen(name);

    if(length + 2 > sizeof(dotted)) return false;

    memcpy(dotted, name, length);
    dotted[length]     = '.';
    dotted[length + 1] = '\0';

    return match(pattern, dotted, 0);
}

typedef struct
{
    char  *out;
    size_t size;
    size_t used;
    bool   fits;
} target;

static void put(target *t, char c)
{
    if(t->used + 1 < t->size)
        t->out[t->used++] = c;
    else
        t->fits = false;
}

/** Puts the bytes from @p from up to @p to, a character or more. */
static void put_bytes(target *t, const char *from, const char *to)
{
    while(from < to) put(t, *from++);
}

/**
 * Writes one part, name or extension, of the target: @p pattern applied to @p old, by characters, so that ? takes a
 * whole character of the old name however many bytes it has in UTF-8.
 */
static void target_part(target *t, const char *pattern, size_t pattern_length, const char *old, size_t old_length)
{
    const char *at = old, *old_end = old + old_length, *end = pattern + pattern_length;

    for(const char *p = pattern; p < end;)
    {
        if(*p == '*')
        {
            put_bytes(t, at, old_end);
            at = old_end;
            p++;
            continue;
        }

        // The old name's character at this place: taken by ?, passed over by any other.
        const char *from = at;

        if(at < old_end)
        {
            next(&at);

            if(at > old_end) at = old_end;
        }

        if(*p == '?')
        {
            put_bytes(t, from, at);
            p++;
        }
        else
        {
            const char *literal = p;

            next(&p);

            if(p > end) p = end;

            put_bytes(t, literal, p);
        }
    }
}

bool shell_wildcard_target(const char *pattern, const char *name, char *out, size_t size)
{
    target      t       = {out, size, 0, size > 0};
    const char *dot     = strrchr(pattern, '.');
    const char *old_dot = strrchr(name, '.');
    size_t      base    = dot ? (size_t)(dot - pattern) : strlen(pattern);
    size_t      old     = old_dot ? (size_t)(old_dot - name) : strlen(name);

    // A pattern without an extension keeps none of the old one, unless it ends with *.
    target_part(&t, pattern, base, name, old);

    if(dot)
    {
        const char *extension = old_dot ? old_dot + 1 : "";

        // A trailing dot leaves no extension.
        if(dot[1])
        {
            put(&t, '.');
            target_part(&t, dot + 1, strlen(dot + 1), extension, strlen(extension));
        }
    }

    if(!t.size) return false;

    t.out[t.used < t.size ? t.used : t.size - 1] = '\0';

    // A name made of an extension alone has no dot to start it.
    if(t.used && t.out[t.used - 1] == '.') t.out[--t.used] = '\0';

    return t.fits;
}

bool shell_has_wildcards(const char *pattern) { return strpbrk(pattern, "*?[") != NULL; }

static uint8_t attribute(char c)
{
    switch(toupper((unsigned char)c))
    {
        case 'R':
            return SHELL_ATTR_READ_ONLY;
        case 'H':
            return SHELL_ATTR_HIDDEN;
        case 'S':
            return SHELL_ATTR_SYSTEM;
        case 'D':
            return SHELL_ATTR_DIRECTORY;
        case 'A':
            return SHELL_ATTR_ARCHIVE;
        default:
            return 0;
    }
}

bool shell_attribute_select(const char *spec, shell_attributes *select)
{
    *select = (shell_attributes){0, 0, 0};

    for(char mode = 0; *spec; spec++)
    {
        if(*spec == '-' || *spec == '+')
        {
            mode = *spec;
            continue;
        }

        uint8_t bit = attribute(*spec);

        if(!bit) return false;

        if(mode == '-')
            select->clear |= bit;
        else if(mode == '+')
            select->any |= bit;
        else
            select->set |= bit;

        mode = 0;
    }

    return true;
}

bool shell_attribute_signs(const char *text, shell_attributes *select)
{
    if(*text != '+' && *text != '-') return false;

    bool letters = false;

    for(const char *c = text; *c; c++)
        if(*c != '+' && *c != '-' && !(letters = attribute(*c) != 0)) return false;

    if(!letters) return false;

    for(char sign = 0; *text; text++)
        if(*text == '+' || *text == '-')
            sign = *text;
        else if(sign == '+')
            select->any |= attribute(*text);
        else
            select->clear |= attribute(*text);

    return true;
}

bool shell_attributes_match(const shell_attributes *select, uint8_t attributes)
{
    if((attributes & select->set) != select->set) return false;
    if(attributes & select->clear) return false;

    return !select->any || (attributes & select->any);
}