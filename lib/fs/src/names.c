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

/**
 * Converts one UTF-8 character to its code page bytes: one, or a lead and a trail byte in a double-byte code page; a
 * letter and the combining marks after it that one byte stands for go into that byte (D059). Returns the UTF-8 bytes
 * used, or 0 when it cannot be done.
 */
static size_t to_bytes(const char *text, const nls_codepage *codepage, uint8_t bytes[2], size_t *count)
{ return nls_codepage_encode_utf8(codepage, NULL, text, base_strlen(text), (char *)bytes, count); }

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

        uint8_t bytes[2];
        size_t  count;
        size_t  used = to_bytes(name, codepage, bytes, &count);

        if(!used || !fs_short_char_valid(bytes[0]) || length + count > part_limit) return false;

        // A character of two bytes is never split, and its trail byte is not a letter to upper-case (D056).
        if(count == 2)
        {
            out[(in_extension ? 8 : 0) + length++] = bytes[0];
            out[(in_extension ? 8 : 0) + length++] = bytes[1];
        }
        else
            out[(in_extension ? 8 : 0) + length++] = nls_byte_upper(codepage, bytes[0]);

        name += used;
    }

    // A first byte of 0xE5 marks deleted entries on disk, so it is stored as 0x05: a lead byte too in double-byte
    // code pages, which DOS handled the same way.
    if(out[0] == 0xE5) out[0] = 0x05;

    return true;
}

/** The bytes of a part of a short name without its spaces, decoded as UTF-8 at @p out. Returns the length. */
static size_t format_part(const uint8_t *part, size_t count, const nls_codepage *codepage, char *out, size_t size)
{
    char   bytes[8];
    size_t n = 0;

    for(size_t i = 0; i < count; i++)
        if(part[i] != ' ') bytes[n++] = (char)part[i];

    // Decoded on its own, so that a pair never runs into the next part.
    return nls_codepage_to_utf8(codepage, bytes, n, out, size);
}

size_t fs_short_name_format(const uint8_t name[FS_SHORT_NAME], const nls_codepage *codepage, char *out, size_t size)
{
    char    text[FS_SHORT_UTF8];
    uint8_t base[8];
    size_t  length;

    base_memcpy(base, name, 8);

    if(base[0] == 0x05) base[0] = 0xE5;

    length = format_part(base, 8, codepage, text, sizeof(text));

    if(name[8] != ' ')
    {
        text[length++] = '.';
        length += format_part(name + 8, 3, codepage, text + length, sizeof(text) - length);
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
    char formatted[FS_SHORT_UTF8];

    fs_short_name_format(short_name, codepage, formatted, sizeof(formatted));

    return base_strcmp(formatted, name) != 0;
}

/** Writes the decimal tail "~N" at the end of the 8-byte name part, after at most the basis characters that fit. */
static void apply_tail(uint8_t out[FS_SHORT_NAME], const uint8_t *basis, size_t basis_length, uint32_t number,
                       const nls_codepage *codepage)
{
    char     digits[8];
    unsigned n = 0;

    do digits[n++] = (char)('0' + number % 10);
    while((number /= 10) > 0);

    size_t keep = basis_length;

    if(keep > 7 - n) keep = 7 - n;

    // The tail never cuts a character of two bytes in half.
    size_t whole = 0;

    while(whole < keep)
    {
        size_t size = nls_is_lead_byte(codepage, basis[whole]) && whole + 1 < basis_length ? 2 : 1;

        if(whole + size > keep) break;

        whole += size;
    }

    keep = whole;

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

        uint8_t bytes[2];
        size_t  count   = 1;
        size_t  used    = to_bytes(p, codepage, bytes, &count);
        bool    in_ext  = last_dot && p > last_dot;
        bool    dropped = *p == ' ' || (*p == '.' && !in_ext);

        if(!used)
        {
            uint32_t ignored;
            used     = nls_utf8_decode(p, 4, &ignored);
            used     = used ? used : 1;
            bytes[0] = '_';
            count    = 1;
        }
        else if(!fs_short_char_valid(bytes[0]))
            bytes[0] = '_';

        p += used;

        if(dropped) continue;

        // A character of two bytes goes in whole or not at all, and is not upper-cased (D056).
        if(count == 1) bytes[0] = nls_byte_upper(codepage, bytes[0]);

        uint8_t *part   = in_ext ? extension : basis;
        size_t  *length = in_ext ? &extension_length : &basis_length;
        size_t   limit  = in_ext ? 3 : 8;

        if(*length + count > limit) continue;

        for(size_t k = 0; k < count; k++) part[(*length)++] = bytes[k];
    }

    if(!basis_length) basis[basis_length++] = '_';

    base_memset(out, ' ', FS_SHORT_NAME);
    base_memcpy(out + 8, extension, extension_length);

    for(uint32_t number = 1; number <= 999999; number++)
    {
        apply_tail(out, basis, basis_length, number, codepage);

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

        uint8_t bytes[2] = {'?', 0};
        size_t  count    = 1;
        size_t  used     = *pattern == '?' ? 1 : to_bytes(pattern, codepage, bytes, &count);

        if(!used || (bytes[0] != '?' && !fs_short_char_valid(bytes[0]))) return false;

        // Characters past the part's end are ignored, as DOS does; one of two bytes goes in whole or not at all.
        if(count == 1 && position < limit)
            out[offset + position++] = bytes[0] == '?' ? '?' : nls_byte_upper(codepage, bytes[0]);
        else if(count == 2 && position + 2 <= limit)
        {
            out[offset + position++] = bytes[0];
            out[offset + position++] = bytes[1];
        }
        else
            position = limit;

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

/** The bytes of the character at @p s, one for a byte that is not UTF-8. */
static size_t char_bytes(const char *s, uint32_t *c)
{
    size_t used = nls_utf8_decode(s, 4, c);

    if(used) return used;

    *c = (uint8_t)*s;
    return 1;
}

/**
 * Recursive matcher on UTF-8 characters, with Windows' rules for long names: a * that a dot follows stops at the name's
 * last dot (DOS_STAR), a ? at a dot or at the end matches nothing (DOS_QM), and a dot that a wildcard or the end
 * follows matches the end of a name without an extension (DOS_DOT).
 */
static bool match(const char *p, const char *n)
{
    while(*p)
    {
        if(*p == '*')
        {
            while(*p == '*') p++;

            if(!*p) return true;

            // "*.TXT" takes the last extension: the * may not pass the name's last dot.
            const char *limit = NULL;

            if(*p == '.')
            {
                limit = base_strrchr(n, '.');

                if(!limit) limit = n + base_strlen(n);
            }

            for(const char *at = n;;)
            {
                if(match(p, at)) return true;
                if(!*at || at == limit) return false;

                uint32_t ignored;

                at += char_bytes(at, &ignored);
            }
        }

        if(*p == '?')
        {
            // At a dot or at the end, the ?s left match nothing: "FO??" finds FO, "FO??.TXT" FO.TXT.
            if(!*n || *n == '.')
            {
                while(*p == '?') p++;
                continue;
            }

            uint32_t ignored;

            p++;
            n += char_bytes(n, &ignored);
            continue;
        }

        // "FOO.*", "FOO.???" and "FOO." find FOO, a name without an extension.
        if(*p == '.' && !*n && (!p[1] || p[1] == '*' || p[1] == '?'))
        {
            p++;
            continue;
        }

        if(!*n) return false;

        uint32_t pc, nc;

        p += char_bytes(p, &pc);
        n += char_bytes(n, &nc);

        if(nls_unicode_upper(pc) != nls_unicode_upper(nc)) return false;
    }

    return !*n;
}

bool fs_wildcard_match(const char *pattern, const char *name)
{
    // "*.*" means every name, with or without a dot.
    if(!base_strcmp(pattern, "*.*")) return true;

    return match(pattern, name);
}