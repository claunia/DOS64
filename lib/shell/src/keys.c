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
 * @file keys.c
 * @brief 4DOS key names: [Prefix-]Keyname, and key codes.
 *
 * The scan codes are the BIOS's for a US keyboard.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include <shell/keys.h>

/** The scan codes of the letters and of the digits 1 to 9 and 0, on a US keyboard. */
static const unsigned char letter_scans[26] = {0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17,
                                               0x24, 0x25, 0x26, 0x32, 0x31, 0x18, 0x19, 0x10, 0x13,
                                               0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C};

static unsigned digit_scan(char digit) { return digit == '0' ? 0x0B : (unsigned)(digit - '1' + 0x02); }

static shell_key character(unsigned c, unsigned scan) { return (shell_key){c, scan << 8 | c}; }

static shell_key extended(unsigned scan) { return (shell_key){SHELL_KEY_EXTENDED + scan, scan << 8}; }

shell_key shell_key_typed(unsigned c, unsigned scan) { return c ? character(c, scan) : extended(scan); }

/** F1 to F12's scan codes, plain and with Shift, Ctrl and Alt. */
static unsigned function_scan(int n, char prefix)
{
    if(n <= 10) switch(prefix)
        {
            case 'S':
                return 0x54 + (unsigned)n - 1;
            case 'C':
                return 0x5E + (unsigned)n - 1;
            case 'A':
                return 0x68 + (unsigned)n - 1;
            default:
                return 0x3B + (unsigned)n - 1;
        }

    switch(prefix)
    {
        case 'S':
            return 0x87 + (unsigned)n - 11;
        case 'C':
            return 0x89 + (unsigned)n - 11;
        case 'A':
            return 0x8B + (unsigned)n - 11;
        default:
            return 0x85 + (unsigned)n - 11;
    }
}

static bool same(const char *text, size_t length, const char *word)
{
    if(strlen(word) != length) return false;

    for(size_t i = 0; i < length; i++)
        if(toupper((unsigned char)text[i]) != toupper((unsigned char)word[i])) return false;

    return true;
}

/** A named key with a prefix ('A'lt, 'C'trl, 'S'hift or 0); false when the combination does not exist. */
static bool named(const char *name, size_t length, char prefix, shell_key *key)
{
    static const struct
    {
        const char *name;
        unsigned    plain, ctrl;  ///< Scan codes; the plain character comes from the table below.
        unsigned    character;
    } keys[] = {
        {"Enter", 0x1C, 0x1C, 13},
        {  "Esc", 0x01,    0, 27},
        { "Bksp", 0x0E, 0x0E,  8},
        {  "Tab", 0x0F, 0x94,  9},
        {   "Up", 0x48, 0x8D,  0},
        { "Down", 0x50, 0x91,  0},
        { "Left", 0x4B, 0x73,  0},
        {"Right", 0x4D, 0x74,  0},
        { "PgUp", 0x49, 0x84,  0},
        { "PgDn", 0x51, 0x76,  0},
        { "Home", 0x47, 0x77,  0},
        {  "End", 0x4F, 0x75,  0},
        {  "Ins", 0x52, 0x92,  0},
        {  "Del", 0x53, 0x93,  0},
    };

    // Letters and digits.
    if(length == 1 && isalpha((unsigned char)name[0]))
    {
        unsigned scan = letter_scans[toupper((unsigned char)name[0]) - 'A'];

        switch(prefix)
        {
            case 'A':
                *key = extended(scan);
                return true;
            case 'C':
                *key = character((unsigned)(toupper((unsigned char)name[0]) - 'A' + 1), scan);
                return true;
            case 'S':
                return false;
            default:
                *key = character((unsigned char)name[0], scan);
                return true;
        }
    }

    if(length == 1 && isdigit((unsigned char)name[0]))
    {
        if(prefix == 'A')
        {
            *key = extended(name[0] == '0' ? 0x81 : 0x78 + (unsigned)(name[0] - '1'));
            return true;
        }

        if(prefix) return false;

        *key = character((unsigned char)name[0], digit_scan(name[0]));
        return true;
    }

    // F1 to F12.
    if((length == 2 || length == 3) && toupper((unsigned char)name[0]) == 'F' && isdigit((unsigned char)name[1]))
    {
        int n = atoi(name + 1);

        if(n < 1 || n > 12 || (length == 3 && !isdigit((unsigned char)name[2]))) return false;

        *key = extended(function_scan(n, prefix));
        return true;
    }

    for(size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
    {
        if(!same(name, length, keys[i].name)) continue;

        switch(prefix)
        {
            case 0:
                *key = keys[i].character ? character(keys[i].character, keys[i].plain) : extended(keys[i].plain);
                return true;
            case 'S':
                // Shift goes only with Tab.
                if(keys[i].character != 9) return false;

                *key = extended(0x0F);
                return true;
            case 'C':
                if(keys[i].character == 13)
                    *key = character(10, 0x1C);
                else if(keys[i].character == 8)
                    *key = character(127, 0x0E);
                else if(keys[i].ctrl && keys[i].character != 27)
                    *key = extended(keys[i].ctrl);
                else
                    return false;
                return true;
            default:
                // Alt goes only with Bksp here.
                if(keys[i].character != 8) return false;

                *key = extended(0x0E);
                return true;
        }
    }

    return false;
}

bool shell_key_parse(const char *text, shell_key *key, size_t *used)
{
    size_t length = 0;

    while(text[length] && text[length] != ' ' && text[length] != '\t' && text[length] != ']' && text[length] != '[')
        length++;

    if(!length) return false;

    // @59: a key by its scan code; 13: a character by its code.
    if(text[0] == '@' && length > 1 && strspn(text + 1, "0123456789") >= length - 1)
    {
        long scan = strtol(text + 1, NULL, 10);

        if(scan > 255) return false;

        *key  = extended((unsigned)scan);
        *used = length;
        return true;
    }

    if(strspn(text, "0123456789") >= length && length > 1)
    {
        long code = strtol(text, NULL, 10);

        if(code > 255) return false;

        *key  = character((unsigned)code, 0);
        *used = length;
        return true;
    }

    char        prefix = 0;
    const char *name   = text;
    size_t      n      = length;
    const char *dash   = memchr(text, '-', length);

    if(dash && dash > text && (size_t)(dash - text) < length - 1)
    {
        size_t p = (size_t)(dash - text);

        if(same(text, p, "Alt"))
            prefix = 'A';
        else if(same(text, p, "Ctrl"))
            prefix = 'C';
        else if(same(text, p, "Shift"))
            prefix = 'S';
        else
            return false;

        name = dash + 1;
        n    = length - p - 1;
    }

    if(!named(name, n, prefix, key)) return false;

    *used = length;
    return true;
}