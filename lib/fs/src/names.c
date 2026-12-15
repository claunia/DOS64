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
 * @file names.c
 * @brief DOS file names: 8.3 short names, aliases of long names, and wildcards.
 */

#include <base/string.h>

#include <fs/names.h>

bool fs_short_char_valid(uint8_t c)
{
    if(c >= 0x80) return true;
    if((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) return true;

    return base_strchr("!#$%&'()-@^_`{}~", c) != NULL && c != 0;
}

/** Converts one UTF-8 character to a code page byte. Returns the bytes used, or 0 when it cannot be done. */
static size_t to_byte(const char *text, const nls_codepage *codepage, uint8_t *byte)
{
    uint32_t c;
    size_t   used = nls_utf8_decode(text, 4, &c);

    if(!used || !nls_unicode_to_byte(codepage, c, byte)) return 0;

    return used;
}

bool fs_short_name_parse(const char *name, const nls_codepage *codepage, uint8_t out[FS_SHORT_NAME])
{
    size_t length = 0, part_limit = 8;
    bool   in_extension = false;

    base_memset(out, ' ', FS_SHORT_NAME);

    if(!*name || !base_strcmp(name, ".") || !base_strcmp(name, "..")) return false;

    while(*name)
    {
        if(*name == '.')
        {
            if(in_extension || length == 0) return false;

            in_extension = true;
            length       = 0;
            part_limit   = 3;
            name++;

            // A trailing dot is accepted and means "no extension", as DOS reads it.
            continue;
        }

        uint8_t byte;
        size_t  used = to_byte(name, codepage, &byte);

        if(!used || !fs_short_char_valid(byte) || length == part_limit) return false;

        out[(in_extension ? 8 : 0) + length++] = nls_byte_upper(codepage, byte);
        name += used;
    }

    // A first byte of 0xE5 marks deleted entries on disk, so it is stored as 0x05.
    if(out[0] == 0xE5) out[0] = 0x05;

    return true;
}

size_t fs_short_name_format(const uint8_t name[FS_SHORT_NAME], const nls_codepage *codepage, char *out, size_t size)
{
    char   text[FS_SHORT_TEXT * 4];
    size_t length = 0;

    for(int i = 0; i < 11; i++)
    {
        if(i == 8)
        {
            if(name[8] == ' ') break;

            text[length++] = '.';
        }

        uint8_t byte = name[i];

        if(byte == ' ') continue;
        if(i == 0 && byte == 0x05) byte = 0xE5;

        length += nls_utf8_encode(nls_byte_to_unicode(codepage, byte), text + length);
    }

    text[length] = '\0';
    base_strlcpy(out, text, size);

    return length;
}

bool fs_name_needs_long(const char *name, const nls_codepage *codepage)
{
    uint8_t short_name[FS_SHORT_NAME];

    if(!fs_short_name_parse(name, codepage, short_name)) return true;

    // A valid 8.3 name still needs a long name to keep lower case letters or a trailing dot.
    char formatted[FS_SHORT_TEXT * 4];

    fs_short_name_format(short_name, codepage, formatted, sizeof(formatted));

    return base_strcmp(formatted, name) != 0;
}

/** Writes the decimal tail "~N" at the end of the 8-byte name part, after at most the basis characters that fit. */
static void apply_tail(uint8_t out[FS_SHORT_NAME], const uint8_t *basis, size_t basis_length, uint32_t number)
{
    char     digits[8];
    unsigned n = 0;

    do digits[n++] = (char)('0' + number % 10);
    while((number /= 10) > 0);

    size_t keep = basis_length;

    if(keep > 7 - n) keep = 7 - n;

    for(size_t i = 0; i < 8; i++) out[i] = ' ';
    for(size_t i = 0; i < keep; i++) out[i] = basis[i];

    out[keep] = '~';

    for(unsigned i = 0; i < n; i++) out[keep + 1 + i] = (uint8_t)digits[n - 1 - i];
}

bool fs_alias_make(const char *name, const nls_codepage *codepage, fs_name_exists exists, void *context,
                   uint8_t out[FS_SHORT_NAME])
{
    uint8_t     basis[8], extension[3];
    size_t      basis_length = 0, extension_length = 0;
    const char *last_dot = base_strrchr(name, '.');

    // Leading dots never count; a name that is only dots has no last dot for an extension.
    const char *start = name;

    while(*start == '.') start++;

    if(last_dot && last_dot < start) last_dot = NULL;

    for(const char *p = start; *p;)
    {
        if(p == last_dot)
        {
            p++;
            continue;
        }

        uint8_t byte;
        size_t  used    = to_byte(p, codepage, &byte);
        bool    in_ext  = last_dot && p > last_dot;
        bool    dropped = *p == ' ' || (*p == '.' && !in_ext);

        if(!used)
        {
            uint32_t ignored;
            used = nls_utf8_decode(p, 4, &ignored);
            used = used ? used : 1;
            byte = '_';
        }
        else if(!fs_short_char_valid(byte))
            byte = '_';

        p += used;

        if(dropped) continue;

        byte = nls_byte_upper(codepage, byte);

        if(in_ext)
        {
            if(extension_length < 3) extension[extension_length++] = byte;
        }
        else if(basis_length < 8)
            basis[basis_length++] = byte;
    }

    if(!basis_length) basis[basis_length++] = '_';

    base_memset(out, ' ', FS_SHORT_NAME);
    base_memcpy(out + 8, extension, extension_length);

    for(uint32_t number = 1; number <= 999999; number++)
    {
        apply_tail(out, basis, basis_length, number);

        if(out[0] == 0xE5) out[0] = 0x05;

        if(!exists || !exists(context, out)) return true;
    }

    return false;
}

bool fs_pattern_to_fcb(const char *pattern, const nls_codepage *codepage, uint8_t out[FS_SHORT_NAME])
{
    size_t position = 0, limit = 8, offset = 0;

    base_memset(out, ' ', FS_SHORT_NAME);

    while(*pattern)
    {
        if(*pattern == '.')
        {
            if(offset) return false;

            offset   = 8;
            limit    = 3;
            position = 0;
            pattern++;
            continue;
        }

        if(*pattern == '*')
        {
            while(position < limit) out[offset + position++] = '?';

            pattern++;
            continue;
        }

        uint8_t byte;
        size_t  used = *pattern == '?' ? 1 : to_byte(pattern, codepage, &byte);

        if(*pattern == '?') byte = '?';

        if(!used || (byte != '?' && !fs_short_char_valid(byte))) return false;

        if(position < limit) out[offset + position++] = nls_byte_upper(codepage, byte);

        pattern += used;
    }

    return true;
}

bool fs_fcb_match(const uint8_t pattern[FS_SHORT_NAME], const uint8_t name[FS_SHORT_NAME])
{
    for(int i = 0; i < FS_SHORT_NAME; i++)
        if(pattern[i] != '?' && pattern[i] != name[i]) return false;

    return true;
}

/** Recursive matcher on UTF-8 characters. */
static bool match(const char *p, const char *n)
{
    while(*p)
    {
        if(*p == '*')
        {
            while(*p == '*') p++;

            if(!*p) return true;

            for(const char *at = n;;)
            {
                if(match(p, at)) return true;
                if(!*at) return false;

                uint32_t ignored;
                size_t   used = nls_utf8_decode(at, 4, &ignored);

                at += used ? used : 1;
            }
        }

        if(!*n) return false;

        uint32_t pc, nc;
        size_t   pu = nls_utf8_decode(p, 4, &pc), nu = nls_utf8_decode(n, 4, &nc);

        if(!pu)
        {
            pc = (uint8_t)*p;
            pu = 1;
        }

        if(!nu)
        {
            nc = (uint8_t)*n;
            nu = 1;
        }

        if(pc != '?' && nls_unicode_upper(pc) != nls_unicode_upper(nc)) return false;

        p += pu;
        n += nu;
    }

    return !*n;
}

bool fs_wildcard_match(const char *pattern, const char *name)
{
    size_t length = base_strlen(pattern);

    // "*.*" means every name, with or without a dot.
    if(!base_strcmp(pattern, "*.*")) return true;

    // A pattern ending in a dot asks for names without an extension: "FOO." matches FOO, "*." matches any.
    if(length && pattern[length - 1] == '.')
    {
        if(base_strchr(name, '.')) return false;

        char trimmed[260];

        if(length >= sizeof(trimmed)) return false;

        base_memcpy(trimmed, pattern, length - 1);
        trimmed[length - 1] = '\0';

        return match(trimmed, name);
    }

    return match(pattern, name);
}