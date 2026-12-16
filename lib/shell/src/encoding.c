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