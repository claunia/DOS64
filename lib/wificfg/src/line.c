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
 * @file line.c
 * @brief NET.CFG's Wi-Fi sections: the syntax of their lines, read by the kernel, NET and CONFIGURE, and written by
 * the last two (D296).
 */

#include <base/string.h>
#include <wificfg/wificfg.h>

static bool blank(char c) { return c == ' ' || c == '\t'; }

static bool control(uint8_t c) { return c < 0x20 || c == 0x7F; }

size_t wificfg_content(const char *line, size_t length)
{
    size_t first = 0;

    while(first < length && blank(line[first])) first++;

    if(first < length && line[first] == '#') return 0;

    bool quoted = false;

    for(size_t i = 0; i < length; i++)
        if(line[i] == '"')
            quoted = !quoted;
        else if(line[i] == ';' && !quoted)
        {
            length = i;
            break;
        }

    while(length && (blank(line[length - 1]) || line[length - 1] == '\r')) length--;

    return length;
}

/** The word at @p *at, past blanks, up to a blank: its start in @p word and its length; @p *at moves past it. */
static size_t next_word(const char *line, size_t length, size_t *at, const char **word)
{
    while(*at < length && blank(line[*at])) (*at)++;

    *word = line + *at;

    size_t start = *at;

    while(*at < length && !blank(line[*at])) (*at)++;

    return *at - start;
}

static bool same_word(const char *word, size_t length, const char *keyword)
{ return length == base_strlen(keyword) && !base_strncasecmp(word, keyword, length); }

bool wificfg_is_section(const char *line, size_t length)
{
    if(!length || blank(line[0])) return false;

    size_t      at = 0;
    const char *word;
    size_t      n = next_word(line, length, &at, &word);

    return same_word(word, n, "Wi-Fi") && at == length;
}

bool wificfg_keyword(const char *line, size_t length, const char *keyword)
{
    size_t      at = 0;
    const char *word;
    size_t      n = next_word(line, length, &at, &word);

    return same_word(word, n, keyword);
}

bool wificfg_writable(const void *text, size_t length)
{
    const uint8_t *bytes = text;

    if(!length) return false;

    for(size_t i = 0; i < length; i++)
        if(control(bytes[i])) return false;

    return true;
}

/**
 * Reads a name or passphrase at @p *at, past blanks: between quotes, a quote within doubled, or a word without blanks
 * or quotes. At most @p max bytes into @p out; its length, or -1 when it is missing, not ended, too long or has a
 * control character.
 */
static int value(const char *line, size_t length, size_t *at, uint8_t *out, size_t max)
{
    size_t n = 0;

    while(*at < length && blank(line[*at])) (*at)++;

    if(*at == length) return -1;

    if(line[*at] != '"')
    {
        while(*at < length && !blank(line[*at]))
        {
            if(line[*at] == '"' || n == max) return -1;

            out[n++] = (uint8_t)line[(*at)++];
        }
    }
    else
        for((*at)++;; (*at)++)
        {
            if(*at == length) return -1;

            if(line[*at] == '"')
            {
                if(*at + 1 == length || line[*at + 1] != '"')
                {
                    (*at)++;

                    // A value ends at a blank, or at the end of the line.
                    if(*at < length && !blank(line[*at])) return -1;

                    break;
                }

                (*at)++;
            }

            if(n == max) return -1;

            out[n++] = (uint8_t)line[*at];
        }

    return n && wificfg_writable(out, n) ? (int)n : -1;
}

const char *wificfg_parse_network(const char *line, size_t length, wificfg_network *network)
{
    size_t      at = 0;
    const char *word;
    size_t      n = next_word(line, length, &at, &word);

    base_memset(network, 0, sizeof(*network));

    if(!same_word(word, n, "Network")) return "Not a Network line";

    int ssid = value(line, length, &at, network->ssid, WIFICFG_SSID_MAX);

    if(ssid < 0) return "Network name missing, not ended, longer than 32 bytes or with control characters";

    network->ssid_length = (uint8_t)ssid;
    n                    = next_word(line, length, &at, &word);

    if(!n) return NULL;

    if(!same_word(word, n, "Passphrase")) return "Only Passphrase may follow the network's name";

    int passphrase = value(line, length, &at, (uint8_t *)network->passphrase, WIFICFG_PASSPHRASE_MAX);

    if(passphrase < 0)
    {
        base_memset(network, 0, sizeof(*network));
        return "Passphrase missing, not ended, longer than 64 characters or with control characters";
    }

    network->passphrase_length = (uint8_t)passphrase;

    if(next_word(line, length, &at, &word))
    {
        base_memset(network, 0, sizeof(*network));
        return "Nothing may follow the passphrase";
    }

    return NULL;
}

const char *wificfg_parse_bind(const char *line, size_t length, char driver[WIFICFG_DRIVER], uint8_t *number)
{
    size_t      at = 0;
    const char *word;
    size_t      n = next_word(line, length, &at, &word);

    if(!same_word(word, n, "Bind")) return "Not a Bind line";

    n = next_word(line, length, &at, &word);

    if(!n || n >= WIFICFG_DRIVER) return "Bind's driver name missing or too long";

    for(size_t i = 0; i < n; i++) driver[i] = (char)base_toupper(word[i]);

    driver[n] = '\0';

    const char *which;
    size_t      w     = next_word(line, length, &at, &which);
    unsigned    value = 1;

    if(w)
    {
        if(which[0] != '#' || w < 2 || w > 4 || next_word(line, length, &at, &word))
            return "Bind's card number must be #1 to #255";

        value = 0;

        for(size_t i = 1; i < w; i++)
        {
            if(which[i] < '0' || which[i] > '9') return "Bind's card number must be #1 to #255";

            value = value * 10 + (unsigned)(which[i] - '0');
        }

        if(value < 1 || value > 255) return "Bind's card number must be #1 to #255";
    }

    *number = (uint8_t)value;
    return NULL;
}

/** Appends @p text, @p length bytes, at @p *at of @p out, quoted: false when it does not fit. */
static bool quote(char *out, size_t size, size_t *at, const void *text, size_t length)
{
    const char *bytes = text;

    if(*at + 1 >= size) return false;

    out[(*at)++] = '"';

    for(size_t i = 0; i < length; i++)
    {
        if(*at + (bytes[i] == '"' ? 2 : 1) >= size) return false;

        if(bytes[i] == '"') out[(*at)++] = '"';

        out[(*at)++] = bytes[i];
    }

    if(*at + 1 >= size) return false;

    out[(*at)++] = '"';
    return true;
}

static bool append(char *out, size_t size, size_t *at, const char *text)
{
    size_t length = base_strlen(text);

    if(*at + length >= size) return false;

    base_memcpy(out + *at, text, length);
    *at += length;
    return true;
}

size_t wificfg_format_network(const wificfg_network *network, char *out, size_t size)
{
    size_t at = 0;

    if(!size) return 0;

    out[0] = '\0';

    if(network->ssid_length > WIFICFG_SSID_MAX || network->passphrase_length > WIFICFG_PASSPHRASE_MAX ||
       !wificfg_writable(network->ssid, network->ssid_length) ||
       (network->passphrase_length && !wificfg_writable(network->passphrase, network->passphrase_length)))
        return 0;

    if(!append(out, size, &at, "    Network ") || !quote(out, size, &at, network->ssid, network->ssid_length))
    {
        out[0] = '\0';
        return 0;
    }

    if(network->passphrase_length && (!append(out, size, &at, " Passphrase ") ||
                                      !quote(out, size, &at, network->passphrase, network->passphrase_length)))
    {
        base_memset(out, 0, size);
        return 0;
    }

    out[at] = '\0';
    return at;
}