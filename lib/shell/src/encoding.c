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
 * @file encoding.c
 * @brief Lines of command text as UTF-8, whether they were written in UTF-8 or in a code page.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <shell/encoding.h>

bool shell_is_utf8(const char *text, size_t length)
{
    for(size_t i = 0; i < length;)
    {
        if((unsigned char)text[i] < 0x80)
        {
            i++;
            continue;
        }

        uint32_t character;
        size_t   used = nls_utf8_decode(text + i, length - i, &character);

        if(!used) return false;

        i += used;
    }

    return true;
}

size_t shell_line_to_utf8(const char *line, size_t length, const nls_codepage *codepage, char *out, size_t size)
{
    size_t n = 0;

    if(shell_is_utf8(line, length))
    {
        // Valid UTF-8 is kept, cut at a character's start when it does not fit.
        n = length < size - 1 ? length : size - 1;

        if(n < length)
            while(n && ((unsigned char)line[n] & 0xC0) == 0x80) n--;

        memcpy(out, line, n);
        out[n] = '\0';
        return n;
    }

    if(!codepage) codepage = nls_codepage_find(437);

    for(size_t i = 0; i < length; i++)
    {
        unsigned char byte = (unsigned char)line[i];
        char          encoded[3 * NLS_SEQUENCE_MAX];
        size_t        bytes = 1;

        encoded[0] = (char)byte;

        if(byte >= 0x80)
        {
            // A byte may stand for a letter and its combining marks (D059).
            uint32_t characters[NLS_SEQUENCE_MAX];
            size_t   count = codepage ? nls_byte_to_characters(codepage, byte, characters) : 0;

            bytes = 0;

            for(size_t k = 0; k < count; k++) bytes += nls_utf8_encode(characters[k], encoded + bytes);

            if(!bytes) bytes = nls_utf8_encode(NLS_REPLACEMENT_CHARACTER, encoded);
        }

        if(n + bytes > size - 1) break;

        memcpy(out + n, encoded, bytes);
        n += bytes;
    }

    out[n] = '\0';
    return n;
}

char *shell_text_to_utf8(const char *text, size_t length, const nls_codepage *codepage, size_t *converted)
{
    // A byte of a code page takes at most 3 bytes in UTF-8 for each character it stands for.
    size_t capacity = length * 3 * NLS_SEQUENCE_MAX + 1;
    char  *out      = malloc(capacity);
    size_t n        = 0;

    if(!out) return NULL;

    for(size_t at = 0; at < length;)
    {
        const char *end  = memchr(text + at, '\n', length - at);
        size_t      line = end ? (size_t)(end - text - at) + 1 : length - at;

        n += shell_line_to_utf8(text + at, line, codepage, out + n, capacity - n);
        at += line;
    }

    out[n] = '\0';

    if(converted) *converted = n;

    return out;
}

static bool spelled(const nls_codepage *codepage, const char *name, size_t length)
{ return !codepage || nls_codepage_spells_utf8(codepage, NULL, name, length); }

size_t shell_screen_text(const char *text, const nls_codepage *codepage, char *out, size_t size)
{
    size_t n = 0, length = strlen(text);

    if(!codepage) codepage = nls_codepage_find(437);

    for(size_t i = 0; i < length;)
    {
        char   bytes[2];
        size_t count = 1, used = 1;

        if((uint8_t)text[i] < 0x80)
            bytes[0] = text[i];
        else
            used = codepage ? nls_codepage_encode_utf8(codepage, NULL, text + i, length - i, bytes, &count) : 0;

        // A character the code page lacks is a ?, as the console shows it.
        if(!used)
        {
            uint32_t ignored;

            used     = nls_utf8_decode(text + i, length - i, &ignored);
            used     = used ? used : 1;
            bytes[0] = '?';
            count    = 1;
        }

        if(n + count >= size) break;

        memcpy(out + n, bytes, count);
        n += count;
        i += used;
    }

    out[n] = '\0';
    return n;
}

const char *shell_listed_name(const char *name, const char *alias, const nls_codepage *codepage)
{ return !alias || !alias[0] || spelled(codepage, name, strlen(name)) ? name : alias; }

static size_t separators(const char *path)
{
    size_t count = 0;

    for(; *path; path++) count += *path == '\\';

    return count;
}

size_t shell_listed_path(const char *long_path, const char *short_path, const nls_codepage *codepage, char *out,
                         size_t size)
{
    size_t n = 0;

    if(!size) return 0;

    out[0] = '\0';

    if(spelled(codepage, long_path, strlen(long_path)) || !short_path ||
       separators(long_path) != separators(short_path))
    {
        snprintf(out, size, "%s",
                 !short_path || spelled(codepage, long_path, strlen(long_path)) ? long_path : short_path);
        return strlen(out);
    }

    // Name by name, the long one where the code page spells it, else the short one.
    while(*long_path)
    {
        size_t      long_length  = strcspn(long_path, "\\");
        size_t      short_length = strcspn(short_path, "\\");
        bool        own          = spelled(codepage, long_path, long_length);
        const char *name         = own ? long_path : short_path;
        size_t      length       = own ? long_length : short_length;
        bool        more         = long_path[long_length] != '\0';

        if(n + length + more >= size) break;

        memcpy(out + n, name, length);
        n += length;

        if(more) out[n++] = '\\';

        out[n] = '\0';
        long_path += long_length + more;
        short_path += short_length + (short_path[short_length] != '\0');
    }

    return n;
}

/** A name of a path: where it starts, and its length. */
typedef struct
{
    const char *at;
    size_t      length;
} path_name;

/**
 * The names of @p path between its backslashes, or slashes, which programs take as well, at most @p most; returns how
 * many, or @p most + 1 for more.
 */
static size_t split_names(const char *path, path_name *names, size_t most)
{
    size_t count = 0;

    for(;;)
    {
        size_t length = strcspn(path, "\\/");

        if(count == most) return most + 1;

        names[count].at     = path;
        names[count].length = length;
        count++;

        if(!path[length]) return count;

        path += length + 1;
    }
}

static bool is_dots(const path_name *name)
{ return (name->length == 1 && name->at[0] == '.') || (name->length == 2 && !strncmp(name->at, "..", 2)); }

/**
 * Where the names of a path given, @p count of them before @p last (a trailing empty one left out), start to match the
 * last names of a full path of @p names: after its last . or .. name; @p count + 1 when they cannot be matched.
 */
static size_t matched_from(const path_name *given, size_t last, size_t names, const nls_codepage *codepage)
{
    size_t first = 0;

    for(size_t i = 0; i < last; i++)
        if(is_dots(&given[i])) first = i + 1;

    // A name before a . or .. has no name of the full path to stand for it.
    for(size_t i = 0; i < first; i++)
        if(!spelled(codepage, given[i].at, given[i].length)) return last + 1;

    return last - first > names ? last + 1 : first;
}

size_t shell_listed_given(const char *path, const char *short_path, const nls_codepage *codepage, char *out,
                          size_t size)
{
    enum
    {
        MOST = 128
    };

    path_name given[MOST], full[MOST];

    if(!size) return 0;

    // A drive before a relative path is kept as it is, as the names of the path are matched alone.
    size_t drive = path[0] && path[1] == ':' ? 2 : 0;
    size_t count = split_names(path + drive, given, MOST);
    size_t names = short_path ? split_names(short_path, full, MOST) : 0;
    size_t last  = count > 1 && count <= MOST && !given[count - 1].length ? count - 1 : count;
    size_t first = spelled(codepage, path, strlen(path)) || !short_path || count > MOST || names > MOST
                       ? last + 1
                       : matched_from(given, last, names, codepage);

    if(first > last)
    {
        snprintf(out, size, "%s", path);
        return strlen(out);
    }

    size_t n = (size_t)snprintf(out, size, "%.*s", (int)drive, path);

    if(n >= size) return size - 1;

    for(size_t i = 0; i < count; i++)
    {
        const path_name *name = &given[i];

        if(i >= first && i < last && !spelled(codepage, name->at, name->length)) name = &full[names - (last - i)];

        if(n + name->length + (i > 0) >= size) break;

        // The separator as given, a backslash or a slash.
        if(i > 0) out[n++] = given[i].at[-1];

        memcpy(out + n, name->at, name->length);
        n += name->length;
    }

    out[n] = '\0';
    return n;
}