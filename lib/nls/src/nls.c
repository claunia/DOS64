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
 * @file nls.c
 * @brief Code pages, Unicode, UTF-8 and UTF-16.
 */

#include <nls/codepage.h>

const nls_codepage *nls_codepage_find(uint16_t number)
{
    for(unsigned i = 0; i < nls_codepage_count; i++)
        if(nls_codepages[i].number == number) return &nls_codepages[i];

    return NULL;
}

uint32_t nls_byte_to_unicode(const nls_codepage *codepage, uint8_t byte)
{ return byte < 0x80 ? byte : codepage->to_unicode[byte - 0x80]; }

bool nls_unicode_to_byte(const nls_codepage *codepage, uint32_t character, uint8_t *byte)
{
    if(character < 0x80)
    {
        *byte = (uint8_t)character;
        return true;
    }

    for(unsigned i = 0; i < 128; i++)
        if(codepage->to_unicode[i] == character && character != NLS_REPLACEMENT_CHARACTER)
        {
            *byte = (uint8_t)(0x80 + i);
            return true;
        }

    return false;
}

size_t nls_byte_to_characters(const nls_codepage *codepage, uint8_t byte, uint32_t out[NLS_SEQUENCE_MAX])
{
    out[0] = nls_byte_to_unicode(codepage, byte);

    if(out[0] != NLS_REPLACEMENT_CHARACTER || !codepage->sequences) return 1;

    // The first form of a byte is its NFC.
    for(const uint16_t *entry = codepage->sequences; entry[0]; entry += 2 + entry[1])
        if(entry[0] == byte)
        {
            for(unsigned i = 0; i < entry[1]; i++) out[i] = entry[2 + i];

            return entry[1];
        }

    return 1;
}

size_t nls_characters_to_byte(const nls_codepage *codepage, const uint32_t *characters, size_t count, uint8_t *byte)
{
    size_t longest = 0;

    if(!count) return 0;

    if(codepage->sequences)
        for(const uint16_t *entry = codepage->sequences; entry[0]; entry += 2 + entry[1])
        {
            size_t length = entry[1];
            bool   same   = length <= count && length > longest;

            for(size_t i = 0; same && i < length; i++) same = characters[i] == entry[2 + i];

            if(!same) continue;

            longest = length;
            *byte   = (uint8_t)entry[0];
        }

    if(longest) return longest;

    return nls_unicode_to_byte(codepage, characters[0], byte) ? 1 : 0;
}

bool nls_codepage_moved_ascii(uint16_t number, uint8_t *ascii, uint8_t *moved)
{
    if(number != 60258) return false;

    *ascii = 'I';
    *moved = 0xF2;
    return true;
}

bool nls_is_combining(uint32_t c)
{
    return (c >= 0x0300 && c <= 0x036F) || (c >= 0x1AB0 && c <= 0x1AFF) || (c >= 0x1DC0 && c <= 0x1DFF) ||
           (c >= 0x20D0 && c <= 0x20FF) || (c >= 0xFE20 && c <= 0xFE2F);
}

uint8_t nls_byte_upper(const nls_codepage *codepage, uint8_t byte)
{
    if(byte >= 'a' && byte <= 'z') return (uint8_t)(byte - 'a' + 'A');

    return byte < 0x80 ? byte : codepage->upper[byte - 0x80];
}

uint32_t nls_unicode_upper(uint32_t c)
{
    if(c >= 'a' && c <= 'z') return c - 0x20;

    if(c < 0xE0) return c;

    if(c <= 0xFE) return c == 0xF7 ? c : c - 0x20;  // Latin-1, except the division sign
    if(c == 0xFF) return 0x178;

    // Latin Extended-A pairs: upper case on even code points, then on odd ones from 0x139.
    if(c >= 0x100 && c <= 0x137) return c & ~1U;
    if(c >= 0x139 && c <= 0x148) return (c & 1) ? c : c - 1;
    if(c >= 0x14A && c <= 0x177) return c & ~1U;
    if(c >= 0x179 && c <= 0x17E) return (c & 1) ? c : c - 1;

    // Latin Extended-B's pairs with the capital first, and Latin Extended Additional's (Vietnamese, Yoruba).
    if(c >= 0x1CE && c <= 0x1DC) return (c & 1) ? c : c - 1;
    if((c >= 0x1DE && c <= 0x1EF) || (c >= 0x1F8 && c <= 0x21F) || (c >= 0x222 && c <= 0x233)) return c & ~1U;
    if((c >= 0x1E00 && c <= 0x1E95) || (c >= 0x1EA0 && c <= 0x1EFF)) return c & ~1U;

    // The African and IPA letters of FreeDOS's code pages, whose capitals are elsewhere.
    static const uint16_t letters[][2] = {
        {0x0180, 0x0243},
        {0x0199, 0x0198},
        {0x019A, 0x023D},
        {0x01B4, 0x01B3},
        {0x01B6, 0x01B5},
        {0x01DD, 0x018E},
        {0x0247, 0x0246},
        {0x0253, 0x0181},
        {0x0254, 0x0186},
        {0x0256, 0x0189},
        {0x0257, 0x018A},
        {0x0259, 0x018F},
        {0x025B, 0x0190},
        {0x0260, 0x0193},
        {0x0263, 0x0194},
        {0x0268, 0x0197},
        {0x0269, 0x0196},
        {0x0272, 0x019D},
        {0x0275, 0x019F},
        {0x0283, 0x01A9},
        {0x028A, 0x01B1},
        {0x028B, 0x01B2},
        {0x028C, 0x0245},
        {0x0292, 0x01B7},
        {0xA7B9, 0xA7B8}
    };

    for(unsigned i = 0; i < sizeof(letters) / sizeof(letters[0]); i++)
        if(letters[i][0] == c) return letters[i][1];

    if(c == 0x3C2) return 0x3A3;  // Final sigma
    if(c >= 0x3B1 && c <= 0x3C9) return c - 0x20;
    if(c >= 0x430 && c <= 0x44F) return c - 0x20;
    if(c >= 0x450 && c <= 0x45F) return c - 0x50;

    return c;
}

size_t nls_utf8_decode(const char *text, size_t length, uint32_t *character)
{
    const uint8_t *s = (const uint8_t *)text;

    if(!length) return 0;

    if(s[0] < 0x80)
    {
        *character = s[0];
        return 1;
    }

    size_t   count;
    uint32_t c, minimum;

    if((s[0] & 0xE0) == 0xC0)
    {
        count   = 2;
        c       = s[0] & 0x1F;
        minimum = 0x80;
    }
    else if((s[0] & 0xF0) == 0xE0)
    {
        count   = 3;
        c       = s[0] & 0x0F;
        minimum = 0x800;
    }
    else if((s[0] & 0xF8) == 0xF0)
    {
        count   = 4;
        c       = s[0] & 0x07;
        minimum = 0x10000;
    }
    else
        return 0;

    if(length < count) return 0;

    for(size_t i = 1; i < count; i++)
    {
        if((s[i] & 0xC0) != 0x80) return 0;

        c = c << 6 | (s[i] & 0x3F);
    }

    if(c < minimum || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) return 0;

    *character = c;

    return count;
}

size_t nls_utf8_encode(uint32_t c, char *out)
{
    if(c < 0x80)
    {
        out[0] = (char)c;
        return 1;
    }

    if(c < 0x800)
    {
        out[0] = (char)(0xC0 | c >> 6);
        out[1] = (char)(0x80 | (c & 0x3F));
        return 2;
    }

    if(c >= 0xD800 && c <= 0xDFFF) return 0;

    if(c < 0x10000)
    {
        out[0] = (char)(0xE0 | c >> 12);
        out[1] = (char)(0x80 | ((c >> 6) & 0x3F));
        out[2] = (char)(0x80 | (c & 0x3F));
        return 3;
    }

    if(c > 0x10FFFF) return 0;

    out[0] = (char)(0xF0 | c >> 18);
    out[1] = (char)(0x80 | ((c >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((c >> 6) & 0x3F));
    out[3] = (char)(0x80 | (c & 0x3F));

    return 4;
}

size_t nls_utf16_to_utf8(const uint16_t *in, size_t units, char *out, size_t size)
{
    size_t length = 0;

    for(size_t i = 0; i < units && in[i]; i++)
    {
        uint32_t c = in[i];

        if(c >= 0xD800 && c <= 0xDBFF && i + 1 < units && in[i + 1] >= 0xDC00 && in[i + 1] <= 0xDFFF)
            c = 0x10000 + ((c - 0xD800) << 10) + (in[++i] - 0xDC00);
        else if(c >= 0xD800 && c <= 0xDFFF)
            c = NLS_REPLACEMENT_CHARACTER;

        char   bytes[4];
        size_t n = nls_utf8_encode(c, bytes);

        for(size_t j = 0; j < n; j++, length++)
            if(length + 1 < size) out[length] = bytes[j];
    }

    if(size) out[length < size ? length : size - 1] = '\0';

    return length;
}

size_t nls_utf8_to_utf16(const char *in, uint16_t *out, size_t max)
{
    size_t length = 0;

    while(*in)
    {
        uint32_t c;
        size_t   used = nls_utf8_decode(in, 4, &c);

        if(!used) return (size_t)-1;

        in += used;

        if(c >= 0x10000)
        {
            if(length + 2 > max) return (size_t)-1;

            c -= 0x10000;
            out[length++] = (uint16_t)(0xD800 + (c >> 10));
            out[length++] = (uint16_t)(0xDC00 + (c & 0x3FF));
        }
        else
        {
            if(length + 1 > max) return (size_t)-1;

            out[length++] = (uint16_t)c;
        }
    }

    return length;
}

int nls_utf8_casecmp(const char *a, const char *b)
{
    for(;;)
    {
        uint32_t x = 0, y = 0;
        size_t   na = *a ? nls_utf8_decode(a, 4, &x) : 0;
        size_t   nb = *b ? nls_utf8_decode(b, 4, &y) : 0;

        // Malformed bytes compare as themselves.
        if(*a && !na)
        {
            x  = (uint8_t)*a;
            na = 1;
        }

        if(*b && !nb)
        {
            y  = (uint8_t)*b;
            nb = 1;
        }

        x = nls_unicode_upper(x);
        y = nls_unicode_upper(y);

        if(x != y || !x) return x < y ? -1 : x > y ? 1 : 0;

        a += na;
        b += nb;
    }
}