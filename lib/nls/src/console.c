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
 * @file console.c
 * @brief The console's text: UTF-8 shown in the screen's code page, and typed code page characters given as UTF-8.
 */

#include <nls/console.h>

/// The arms of a box drawing character: none, light (1), heavy (2) or double (3) up, down, left and right.
#define ARMS(up, down, left, right) (uint8_t)((up) << 6 | (down) << 4 | (left) << 2 | (right))

/** The arms of U+2500 to U+257F; 0 for the diagonals. */
static const uint8_t box_arms[0x80] = {ARMS(0, 0, 1, 1),
                                       ARMS(0, 0, 2, 2),
                                       ARMS(1, 1, 0, 0),
                                       ARMS(2, 2, 0, 0),
                                       ARMS(0, 0, 1, 1),
                                       ARMS(0, 0, 2, 2),
                                       ARMS(1, 1, 0, 0),
                                       ARMS(2, 2, 0, 0),
                                       ARMS(0, 0, 1, 1),
                                       ARMS(0, 0, 2, 2),
                                       ARMS(1, 1, 0, 0),
                                       ARMS(2, 2, 0, 0),
                                       ARMS(0, 1, 0, 1),
                                       ARMS(0, 1, 0, 2),
                                       ARMS(0, 2, 0, 1),
                                       ARMS(0, 2, 0, 2),
                                       ARMS(0, 1, 1, 0),
                                       ARMS(0, 1, 2, 0),
                                       ARMS(0, 2, 1, 0),
                                       ARMS(0, 2, 2, 0),
                                       ARMS(1, 0, 0, 1),
                                       ARMS(1, 0, 0, 2),
                                       ARMS(2, 0, 0, 1),
                                       ARMS(2, 0, 0, 2),
                                       ARMS(1, 0, 1, 0),
                                       ARMS(1, 0, 2, 0),
                                       ARMS(2, 0, 1, 0),
                                       ARMS(2, 0, 2, 0),
                                       ARMS(1, 1, 0, 1),
                                       ARMS(1, 1, 0, 2),
                                       ARMS(2, 1, 0, 1),
                                       ARMS(1, 2, 0, 1),
                                       ARMS(2, 2, 0, 1),
                                       ARMS(2, 1, 0, 2),
                                       ARMS(1, 2, 0, 2),
                                       ARMS(2, 2, 0, 2),
                                       ARMS(1, 1, 1, 0),
                                       ARMS(1, 1, 2, 0),
                                       ARMS(2, 1, 1, 0),
                                       ARMS(1, 2, 1, 0),
                                       ARMS(2, 2, 1, 0),
                                       ARMS(2, 1, 2, 0),
                                       ARMS(1, 2, 2, 0),
                                       ARMS(2, 2, 2, 0),
                                       ARMS(0, 1, 1, 1),
                                       ARMS(0, 1, 2, 1),
                                       ARMS(0, 1, 1, 2),
                                       ARMS(0, 1, 2, 2),
                                       ARMS(0, 2, 1, 1),
                                       ARMS(0, 2, 2, 1),
                                       ARMS(0, 2, 1, 2),
                                       ARMS(0, 2, 2, 2),
                                       ARMS(1, 0, 1, 1),
                                       ARMS(1, 0, 2, 1),
                                       ARMS(1, 0, 1, 2),
                                       ARMS(1, 0, 2, 2),
                                       ARMS(2, 0, 1, 1),
                                       ARMS(2, 0, 2, 1),
                                       ARMS(2, 0, 1, 2),
                                       ARMS(2, 0, 2, 2),
                                       ARMS(1, 1, 1, 1),
                                       ARMS(1, 1, 2, 1),
                                       ARMS(1, 1, 1, 2),
                                       ARMS(1, 1, 2, 2),
                                       ARMS(2, 1, 1, 1),
                                       ARMS(1, 2, 1, 1),
                                       ARMS(2, 2, 1, 1),
                                       ARMS(2, 1, 2, 1),
                                       ARMS(2, 1, 1, 2),
                                       ARMS(1, 2, 2, 1),
                                       ARMS(1, 2, 1, 2),
                                       ARMS(2, 1, 2, 2),
                                       ARMS(1, 2, 2, 2),
                                       ARMS(2, 2, 2, 1),
                                       ARMS(2, 2, 1, 2),
                                       ARMS(2, 2, 2, 2),
                                       ARMS(0, 0, 1, 1),
                                       ARMS(0, 0, 2, 2),
                                       ARMS(1, 1, 0, 0),
                                       ARMS(2, 2, 0, 0),
                                       ARMS(0, 0, 3, 3),
                                       ARMS(3, 3, 0, 0),
                                       ARMS(0, 1, 0, 3),
                                       ARMS(0, 3, 0, 1),
                                       ARMS(0, 3, 0, 3),
                                       ARMS(0, 1, 3, 0),
                                       ARMS(0, 3, 1, 0),
                                       ARMS(0, 3, 3, 0),
                                       ARMS(1, 0, 0, 3),
                                       ARMS(3, 0, 0, 1),
                                       ARMS(3, 0, 0, 3),
                                       ARMS(1, 0, 3, 0),
                                       ARMS(3, 0, 1, 0),
                                       ARMS(3, 0, 3, 0),
                                       ARMS(1, 1, 0, 3),
                                       ARMS(3, 3, 0, 1),
                                       ARMS(3, 3, 0, 3),
                                       ARMS(1, 1, 3, 0),
                                       ARMS(3, 3, 1, 0),
                                       ARMS(3, 3, 3, 0),
                                       ARMS(0, 1, 3, 3),
                                       ARMS(0, 3, 1, 1),
                                       ARMS(0, 3, 3, 3),
                                       ARMS(1, 0, 3, 3),
                                       ARMS(3, 0, 1, 1),
                                       ARMS(3, 0, 3, 3),
                                       ARMS(1, 1, 3, 3),
                                       ARMS(3, 3, 1, 1),
                                       ARMS(3, 3, 3, 3),
                                       ARMS(0, 1, 0, 1),
                                       ARMS(0, 1, 1, 0),
                                       ARMS(1, 0, 1, 0),
                                       ARMS(1, 0, 0, 1),
                                       0,
                                       0,
                                       0,
                                       ARMS(0, 0, 1, 0),
                                       ARMS(1, 0, 0, 0),
                                       ARMS(0, 0, 0, 1),
                                       ARMS(0, 1, 0, 0),
                                       ARMS(0, 0, 2, 0),
                                       ARMS(2, 0, 0, 0),
                                       ARMS(0, 0, 0, 2),
                                       ARMS(0, 2, 0, 0),
                                       ARMS(0, 0, 1, 2),
                                       ARMS(1, 2, 0, 0),
                                       ARMS(0, 0, 2, 1),
                                       ARMS(2, 1, 0, 0)};

/** The characters of the glyphs DOS fonts have for bytes 01h to 1Fh; 0 for the bytes the screen obeys instead. */
static const uint16_t low_glyphs[0x20] = {0,      0x263A, 0x263B, 0x2665, 0x2666, 0x2663, 0x2660, 0,
                                          0,      0,      0,      0x2642, 0x2640, 0,      0x266B, 0x263C,
                                          0x25BA, 0x25C4, 0x2195, 0x203C, 0x00B6, 0x00A7, 0x25AC, 0x21A8,
                                          0x2191, 0x2193, 0x2192, 0x2190, 0x221F, 0x2194, 0x25B2, 0x25BC};

/** The nearest ASCII character of U+00A0 to U+017F: the letter without its accent; '?' when there is none. */
static const char latin_nearest[] = " !cL?Y|?\"ca<--R-o?23'u?.,1o>????"
                                    "AAAAAAACEEEEIIIIDNOOOOOxOUUUUY?s"
                                    "aaaaaaaceeeeiiiidnooooo/ouuuuy?y"
                                    "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiIiJjKkkLlLlLlLlLlNnNnNnnNnOoOo"
                                    "OoOoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";

/** Characters that stand for others: the character, then up to three to try in turn. */
static const uint16_t similar[][4] = {
    {0x2010, '-'},
    {0x2011, '-'},
    {0x2012, '-'},
    {0x2013, '-'},
    {0x2014, '-'},
    {0x2015, '-'},
    {0x2212, '-'},
    {0x2018, '\''},
    {0x2019, '\''},
    {0x201A, ','},
    {0x201B, '\''},
    {0x2032, '\''},
    {0x201C, '"'},
    {0x201D, '"'},
    {0x201E, '"'},
    {0x201F, '"'},
    {0x2033, '"'},
    {0x2039, '<'},
    {0x203A, '>'},
    {0x2044, '/'},
    {0x2022, 0x2219, 0x00B7, '*'},
    {0x2219, 0x00B7, 0x2022, '.'},
    {0x00B7, 0x2219, '.'},
    {0x2026, '.'},
    {0x2024, '.'},
    {0x2020, '+'},
    {0x2122, 'T'},
    {0x2264, '<'},
    {0x2265, '>'},
    {0x2260, '#'},
    {0x00D7, 'x'},
    {0x25A0, 0x2588, '#'},
    {0x2588, 0x25A0, '#'},
    {0x2593, 0x2592, 0x2591, '#'},
    {0x2592, 0x2591, 0x2593, '#'},
    {0x2591, 0x2592, 0x2593, '#'},
    {0x2580, 0x2588, '#'},
    {0x2584, 0x2588, '#'},
    {0x258C, 0x2588, '#'},
    {0x2590, 0x2588, '#'},
    {0x2571, '/'},
    {0x2572, '\\'},
    {0x2573, 'X'},
};

size_t nls_utf8_sequence_length(uint8_t lead)
{
    if(lead >= 0xC2 && lead <= 0xDF) return 2;
    if(lead >= 0xE0 && lead <= 0xEF) return 3;
    if(lead >= 0xF0 && lead <= 0xF4) return 4;

    return 1;
}

/** The byte of @p character in the code page or among the low glyphs, or -1. */
static int exact_byte(const nls_codepage *codepage, uint32_t character)
{
    uint8_t byte;

    if(character < 0x80) return (int)character;

    if(codepage && nls_unicode_to_byte(codepage, character, &byte)) return byte;

    for(int i = 1; i < 0x20; i++)
        if(low_glyphs[i] == character) return i;

    return character == 0x2302 ? 0x7F : -1;
}

static bool zero_width(uint32_t c)
{
    return (c >= 0x0300 && c <= 0x036F) || (c >= 0x1AB0 && c <= 0x1AFF) || (c >= 0x1DC0 && c <= 0x1DFF) ||
           (c >= 0x20D0 && c <= 0x20FF) || (c >= 0xFE20 && c <= 0xFE2F) || (c >= 0x200B && c <= 0x200F) ||
           (c >= 0x2060 && c <= 0x2064) || (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF || c == 0x00AD;
}

static bool space(uint32_t c)
{ return c == 0x00A0 || (c >= 0x2000 && c <= 0x200A) || c == 0x202F || c == 0x205F || c == 0x3000; }

static uint32_t box_with(uint8_t arms)
{
    for(uint32_t i = 0; i < 0x80; i++)
        if(box_arms[i] == arms) return 0x2500 + i;

    return 0;
}

/** A box drawing character the code page lacks: the same shape with lighter lines, or in ASCII. */
static int box_byte(const nls_codepage *codepage, uint32_t character)
{
    uint8_t  arms = box_arms[character - 0x2500];
    unsigned arm[4], any_double = 0;

    if(!arms) return -1;

    for(int i = 0; i < 4; i++)
    {
        arm[i] = arms >> (6 - 2 * i) & 3;
        any_double |= arm[i] == 3;
    }

    // Half lines become whole ones.
    if(!arm[0] && !arm[1]) arm[2] = arm[3] = arm[2] > arm[3] ? arm[2] : arm[3];
    if(!arm[2] && !arm[3]) arm[0] = arm[1] = arm[0] > arm[1] ? arm[0] : arm[1];

    // Heavy lines as light ones, then every line double when one was, then every line light.
    uint8_t tries[3] = {0, 0, 0};

    for(int i = 0; i < 4; i++)
    {
        unsigned shift = 6 - 2 * (unsigned)i;

        tries[0] |= (uint8_t)((arm[i] == 2 ? 1 : arm[i]) << shift);
        tries[1] |= (uint8_t)((arm[i] && any_double ? 3 : 0) << shift);
        tries[2] |= (uint8_t)((arm[i] ? 1 : 0) << shift);
    }

    for(int t = 0; t < 3; t++)
    {
        uint32_t other = tries[t] ? box_with(tries[t]) : 0;
        int      byte  = other ? exact_byte(codepage, other) : -1;

        if(byte >= 0) return byte;
    }

    if(!arm[0] && !arm[1]) return '-';
    if(!arm[2] && !arm[3]) return '|';

    return '+';
}

int nls_console_byte(const nls_codepage *codepage, uint32_t character)
{
    int byte = exact_byte(codepage, character);

    if(byte >= 0) return byte;

    if(zero_width(character)) return -1;

    if(space(character)) return ' ';

    for(size_t i = 0; i < sizeof(similar) / sizeof(similar[0]); i++)
        if(similar[i][0] == character)
        {
            for(int k = 1; k < 4 && similar[i][k]; k++)
                if((byte = exact_byte(codepage, similar[i][k])) >= 0) return byte;

            break;
        }

    if(character >= 0x2500 && character <= 0x257F && (byte = box_byte(codepage, character)) >= 0) return byte;

    if(character >= 0xA0 && character <= 0x17F) return latin_nearest[character - 0xA0];

    return NLS_CONSOLE_UNKNOWN;
}

size_t nls_console_bytes(const nls_codepage *codepage, const nls_dbcs *dbcs, uint32_t character, uint8_t *out)
{
    // Box drawing and block characters keep one cell, as their pairs would take two.
    bool one_cell = character >= 0x2500 && character <= 0x259F;
    char pair[2];

    if(!one_cell && exact_byte(codepage, character) < 0 && nls_codepage_is_dbcs(codepage) &&
       nls_codepage_encode(codepage, dbcs, character, pair) == 2)
    {
        out[0] = (uint8_t)pair[0];
        out[1] = (uint8_t)pair[1];
        return 2;
    }

    int byte = nls_console_byte(codepage, character);

    if(byte < 0) return 0;

    out[0] = (uint8_t)byte;

    return 1;
}

/** A trail byte: what follows a lead byte in the four double-byte code pages. */
static bool trail_byte(uint8_t byte) { return byte >= 0x40 && byte != 0x7F && byte != 0xFF; }

/** Whether the bytes kept and those written are UTF-8 throughout, but for a sequence cut short at the end. */
static bool all_utf8(const nls_utf8_stream *stream, const uint8_t *in, size_t length)
{
    size_t kept = stream->count, total = kept + length;

    for(size_t i = 0; i < total;)
    {
        char   sequence[4];
        size_t need = nls_utf8_sequence_length(i < kept ? stream->bytes[i] : in[i - kept]);
        size_t have = total - i < need ? total - i : need;

        for(size_t k = 0; k < have; k++) sequence[k] = (char)(i + k < kept ? stream->bytes[i + k] : in[i + k - kept]);

        uint32_t character;

        if(need == 1 && (uint8_t)sequence[0] >= 0x80) return false;

        if(need > 1 && have == need && !nls_utf8_decode(sequence, need, &character)) return false;

        for(size_t k = 1; k < have && have < need; k++)
            if(((uint8_t)sequence[k] & 0xC0) != 0x80) return false;

        i += have;
    }

    return true;
}

/** Code page text of a double-byte code page: its bytes as they are, a lead byte kept with its trail byte. */
static size_t code_page_text(const nls_codepage *codepage, nls_utf8_stream *stream, const uint8_t *in, size_t length,
                             uint8_t *out)
{
    size_t  kept = stream->count, total = kept + length, n = 0;
    uint8_t first[sizeof(stream->bytes)];

    for(size_t k = 0; k < kept; k++) first[k] = stream->bytes[k];

    stream->count = 0;

    for(size_t i = 0; i < total; i++)
    {
        uint8_t b = i < kept ? first[i] : in[i - kept];

        if(!nls_is_lead_byte(codepage, b))
        {
            out[n++] = b;
            continue;
        }

        if(i + 1 == total)
        {
            // Its trail byte comes with the next write.
            stream->bytes[0] = b;
            stream->count    = 1;
            break;
        }

        out[n++] = b;
        out[n++] = i + 1 < kept ? first[i + 1] : in[i + 1 - kept];
        i++;
    }

    return n;
}

/** Whether a byte of the code page stands for @p character with combining marks after it (D059). */
static bool starts_sequence(const nls_codepage *codepage, uint32_t character)
{
    if(!codepage) return false;

    for(const uint16_t *entry = codepage->sequences; entry && entry[0]; entry += 2 + entry[1])
        if(entry[2] == character) return true;

    return false;
}

/** The text kept from the last write and the text written: the byte at @p k of both. */
#define AT(k) ((k) < kept ? held[(k)] : in[(k) - kept])

/**
 * Shows the text kept from the last write and @p in. Unless @p final, a sequence cut short at the end, a lead byte
 * without its trail byte, or a letter that may take combining marks from the next write, is kept for it.
 */
static size_t encode(const nls_codepage *codepage, const nls_dbcs *dbcs, nls_utf8_stream *stream, const uint8_t *in,
                     size_t length, uint8_t *out, bool final)
{
    uint8_t held[sizeof(stream->bytes)];
    size_t  kept  = stream->count;
    size_t  total = kept + length;
    size_t  n     = 0;

    for(size_t k = 0; k < kept; k++) held[k] = stream->bytes[k];

    stream->count = 0;

    for(size_t i = 0; i < total;)
    {
        uint8_t  b    = AT(i);
        size_t   need = nls_utf8_sequence_length(b);
        uint32_t character;

        if(need == 1 && !nls_is_lead_byte(codepage, b) && (b >= 0x80 || !starts_sequence(codepage, b)))
        {
            // ASCII, or a byte that starts no sequence: a code page byte.
            out[n++] = b;
            i++;
            continue;
        }

        char   sequence[4];
        size_t have  = total - i < need ? total - i : need;
        bool   whole = need > 1;

        for(size_t k = 0; k < have; k++)
        {
            sequence[k] = (char)AT(i + k);

            if(k && ((uint8_t)sequence[k] & 0xC0) != 0x80) whole = false;
        }

        if(have < need && whole && !final)
        {
            // Cut short by the end of the write: kept for the next one.
            for(size_t k = 0; k < have; k++) stream->bytes[k] = (uint8_t)sequence[k];

            stream->count = (uint8_t)have;
            return n;
        }

        // An ASCII letter that a byte stands for with marks after it.
        bool letter = need == 1 && b < 0x80 && !nls_is_lead_byte(codepage, b);

        if(letter)
            character = b;
        else if(have < need || need == 1 || !nls_utf8_decode(sequence, need, &character))
        {
            out[n++] = b;
            i++;

            if(!nls_is_lead_byte(codepage, b)) continue;

            // A lead byte of code page text: its trail byte goes with it, which may come with the next write.
            if(i == total)
            {
                if(final) continue;

                n--;
                stream->bytes[0] = b;
                stream->count    = 1;
                return n;
            }

            uint8_t trail = AT(i);

            if(trail_byte(trail))
            {
                out[n++] = trail;
                i++;
            }

            continue;
        }

        if(codepage && codepage->sequences && starts_sequence(codepage, character))
        {
            // A letter and the combining marks after it, which one byte may stand for.
            uint32_t characters[NLS_SEQUENCE_MAX] = {character};
            size_t   ends[NLS_SEQUENCE_MAX]       = {i + need};
            size_t   count = 1, at = i + need;
            bool     more = false;

            while(count < NLS_SEQUENCE_MAX)
            {
                size_t next = at < total ? nls_utf8_sequence_length(AT(at)) : 0;
                char   mark[4];

                if(at == total || at + next > total)
                {
                    more = true;
                    break;
                }

                for(size_t k = 0; k < next; k++) mark[k] = (char)AT(at + k);

                if(next == 1 || !nls_utf8_decode(mark, next, &characters[count]) ||
                   !nls_is_combining(characters[count]))
                    break;

                at += next;
                ends[count++] = at;
            }

            if(more && !final && total - i <= sizeof(stream->bytes))
            {
                // More marks may come with the next write: the letter waits for them.
                for(size_t k = i; k < total; k++) stream->bytes[k - i] = AT(k);

                stream->count = (uint8_t)(total - i);
                return n;
            }

            uint8_t byte;
            size_t  taken = count > 1 ? nls_characters_to_byte(codepage, characters, count, &byte) : 0;

            if(taken > 1)
            {
                out[n++] = byte;
                i        = ends[taken - 1];
                continue;
            }
        }

        uint8_t bytes[2];
        size_t  count = nls_console_bytes(codepage, dbcs, character, bytes);

        for(size_t k = 0; k < count; k++) out[n++] = bytes[k];

        i += need;
    }

    return n;
}

#undef AT

size_t nls_console_encode(const nls_codepage *codepage, const nls_dbcs *dbcs, nls_utf8_stream *stream, const char *text,
                          size_t length, uint8_t *out)
{
    const uint8_t *in = (const uint8_t *)text;

    // The pairs of double-byte code pages often read as UTF-8 too, a sequence at a time, so there a write is UTF-8
    // only when the whole of it is: otherwise it is code page text, as the text filters decide for files (D043).
    if(nls_codepage_is_dbcs(codepage) && !all_utf8(stream, in, length))
        return code_page_text(codepage, stream, in, length, out);

    return encode(codepage, dbcs, stream, in, length, out, false);
}

size_t nls_console_flush(const nls_codepage *codepage, const nls_dbcs *dbcs, nls_utf8_stream *stream, uint8_t *out)
{ return encode(codepage, dbcs, stream, NULL, 0, out, true); }

size_t nls_console_decode_pair(const nls_codepage *codepage, const nls_dbcs *dbcs, uint8_t lead, uint8_t trail,
                               char *out)
{
    const char bytes[2] = {(char)lead, (char)trail};
    uint32_t   character;
    size_t     n = 0;

    if(codepage && nls_codepage_decode(codepage, dbcs, bytes, 2, &character) == 2 &&
       character != NLS_REPLACEMENT_CHARACTER)
        n = nls_utf8_encode(character, out);

    if(n) return n;

    out[0] = NLS_CONSOLE_UNKNOWN;
    return 1;
}

size_t nls_console_decode(const nls_codepage *codepage, uint8_t byte, char *out)
{
    if(byte < 0x80 || !codepage)
    {
        out[0] = (char)byte;
        return 1;
    }

    uint32_t characters[NLS_SEQUENCE_MAX];
    size_t   count = nls_byte_to_characters(codepage, byte, characters), n = 0;

    for(size_t i = 0; i < count; i++) n += nls_utf8_encode(characters[i], out + n);

    if(n) return n;

    out[0] = NLS_CONSOLE_UNKNOWN;
    return 1;
}