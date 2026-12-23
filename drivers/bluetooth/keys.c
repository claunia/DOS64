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
 * @brief BLUETOOTH.INI, the paired devices' keys, read and written over a buffer, and private addresses resolved
 * (D358, D371).
 *
 * Addresses are written as people read them, most significant byte first, separated by colons; keys in hexadecimal,
 * most significant byte first, as the Bluetooth specification prints them; EDIV and Rand as hexadecimal numbers.
 */

#include <dos64/syscalls.h>

#include "keys.h"
#include "smpcrypto.h"

static const char *const kind_names[] = {
    [DOS64_BLUETOOTH_KIND_UNKNOWN] = "Unknown", [DOS64_BLUETOOTH_KIND_COMPUTER] = "Computer",
    [DOS64_BLUETOOTH_KIND_PHONE] = "Phone",     [DOS64_BLUETOOTH_KIND_HEADSET] = "Headset",
    [DOS64_BLUETOOTH_KIND_SPEAKER] = "Speaker", [DOS64_BLUETOOTH_KIND_KEYBOARD] = "Keyboard",
    [DOS64_BLUETOOTH_KIND_MOUSE] = "Mouse",     [DOS64_BLUETOOTH_KIND_COMBO] = "Combo",
    [DOS64_BLUETOOTH_KIND_GAMEPAD] = "Gamepad", [DOS64_BLUETOOTH_KIND_TABLET] = "Tablet",
    [DOS64_BLUETOOTH_KIND_REMOTE] = "Remote",   [DOS64_BLUETOOTH_KIND_INPUT] = "Input",
    [DOS64_BLUETOOTH_KIND_DISPLAY] = "Display", [DOS64_BLUETOOTH_KIND_WATCH] = "Watch",
    [DOS64_BLUETOOTH_KIND_PRINTER] = "Printer", [DOS64_BLUETOOTH_KIND_NETWORK] = "Network",
    [DOS64_BLUETOOTH_KIND_HEALTH] = "Health",   [DOS64_BLUETOOTH_KIND_TOY] = "Toy",
    [DOS64_BLUETOOTH_KIND_TAG] = "Tag",         [DOS64_BLUETOOTH_KIND_OTHER] = "Other",
};

#define KINDS (sizeof(kind_names) / sizeof(kind_names[0]))

const char *bt_kind_name(uint8_t kind)
{ return kind < KINDS && kind_names[kind] ? kind_names[kind] : kind_names[DOS64_BLUETOOTH_KIND_UNKNOWN]; }

/** A piece of the text: a name or a value. */
typedef struct
{
    const char *text;
    size_t      length;
} span;

static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c; }

/** Whether @p s is @p word, without case. */
static bool is(span s, const char *word)
{
    size_t i = 0;

    for(; i < s.length && word[i]; i++)
        if(lower(s.text[i]) != lower(word[i])) return false;

    return i == s.length && !word[i];
}

static span trim(const char *text, size_t length)
{
    while(length && (*text == ' ' || *text == '\t'))
    {
        text++;
        length--;
    }

    while(length && (text[length - 1] == ' ' || text[length - 1] == '\t' || text[length - 1] == '\r')) length--;

    return (span){text, length};
}

static int hex_digit(char c)
{
    if(c >= '0' && c <= '9') return c - '0';

    c = lower(c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/**
 * Reads @p count bytes written most significant first, as 2 * @p count hexadecimal digits, each pair followed by
 * @p separator but the last when it is not NUL, into @p out least significant first.
 */
static bool read_hex(span s, uint8_t *out, size_t count, char separator)
{
    size_t expected = 2 * count + (separator ? count - 1 : 0);

    if(s.length != expected) return false;

    for(size_t i = 0, at = 0; i < count; i++)
    {
        int high = hex_digit(s.text[at]), low = hex_digit(s.text[at + 1]);

        if(high < 0 || low < 0) return false;

        if(separator && i + 1 < count && s.text[at + 2] != separator) return false;

        out[count - 1 - i] = (uint8_t)(high << 4 | low);
        at += separator ? 3 : 2;
    }

    return true;
}

static bool read_address(span s, uint8_t out[6]) { return read_hex(s, out, 6, ':'); }

/** A decimal number up to @p max. */
static bool read_number(span s, unsigned max, unsigned *out)
{
    unsigned value = 0;

    if(!s.length || s.length > 5) return false;

    for(size_t i = 0; i < s.length; i++)
    {
        if(s.text[i] < '0' || s.text[i] > '9') return false;

        value = value * 10 + (unsigned)(s.text[i] - '0');
    }

    if(value > max) return false;

    *out = value;
    return true;
}

/** Yes or No: 1, 0, or -1 for neither. */
static int read_yes(span s) { return is(s, "yes") ? 1 : is(s, "no") ? 0 : -1; }

/** Public or Random: 0, 1, or -1 for neither. */
static int read_type(span s) { return is(s, "public") ? 0 : is(s, "random") ? 1 : -1; }

static void clear(bt_bond *b)
{
    uint8_t *bytes = (uint8_t *)b;

    for(size_t i = 0; i < sizeof(*b); i++) bytes[i] = 0;
}

/** Takes one line of a section into @p b; @p controller is set when its Controller is read. */
static void take(bt_bond *b, span name, span value, bool *controller)
{
    uint8_t  bytes[16];
    unsigned number;
    int      flag;

    if(is(name, "AddressType"))
    {
        if((flag = read_type(value)) >= 0) b->random = flag;
    }
    else if(is(name, "Controller"))
        *controller = read_address(value, b->controller);
    else if(is(name, "Name"))
        bt_copy_name(b->name, (const uint8_t *)value.text, value.length);
    else if(is(name, "Kind"))
    {
        for(size_t i = 0; i < KINDS; i++)
            if(kind_names[i] && is(value, kind_names[i])) b->kind = (uint8_t)i;
    }
    else if(is(name, "LinkKey"))
    {
        if(read_hex(value, b->link_key, 16, 0)) b->keys |= BT_BOND_LINK_KEY;
    }
    else if(is(name, "LinkKeyType"))
    {
        if(read_number(value, 255, &number)) b->link_key_type = (uint8_t)number;
    }
    else if(is(name, "LTK"))
    {
        if(read_hex(value, b->ltk, 16, 0)) b->keys |= BT_BOND_LTK;
    }
    else if(is(name, "EDIV"))
    {
        if(read_hex(value, bytes, 2, 0)) b->ediv = (uint16_t)(bytes[0] | bytes[1] << 8);
    }
    else if(is(name, "Rand"))
        read_hex(value, b->rand, 8, 0);
    else if(is(name, "KeySize"))
    {
        if(read_number(value, 16, &number) && number >= 7) b->key_size = (uint8_t)number;
    }
    else if(is(name, "Authenticated"))
    {
        if((flag = read_yes(value)) >= 0)
            b->ltk_flags = (uint8_t)(flag ? b->ltk_flags | BT_LTK_AUTHENTICATED : b->ltk_flags & ~BT_LTK_AUTHENTICATED);
    }
    else if(is(name, "SecureConnections"))
    {
        if((flag = read_yes(value)) >= 0)
            b->ltk_flags = (uint8_t)(flag ? b->ltk_flags | BT_LTK_SECURE : b->ltk_flags & ~BT_LTK_SECURE);
    }
    else if(is(name, "PeripheralKey"))
    {
        if((flag = read_yes(value)) >= 0)
            b->ltk_flags = (uint8_t)(flag ? b->ltk_flags | BT_LTK_PERIPHERAL : b->ltk_flags & ~BT_LTK_PERIPHERAL);
    }
    else if(is(name, "IRK"))
    {
        if(read_hex(value, b->irk, 16, 0)) b->keys |= BT_BOND_IRK;
    }
    else if(is(name, "IdentityAddress"))
    {
        if(read_address(value, b->identity)) b->keys |= BT_BOND_IDENTITY;
    }
    else if(is(name, "IdentityAddressType"))
    {
        if((flag = read_type(value)) >= 0) b->identity_random = flag;
    }
}

int bt_keys_parse(const char *text, size_t length, bt_bond *bonds, int max)
{
    int      count      = 0;
    bt_bond *current    = NULL;
    bool     controller = false;
    size_t   at         = 0;

    while(at <= length)
    {
        size_t end = at;

        while(end < length && text[end] != '\n') end++;

        span line = trim(text + at, end - at);

        at = end + 1;

        if(!line.length || line.text[0] == ';' || line.text[0] == '#') continue;

        if(line.text[0] == '[')
        {
            // A section ends: kept if it had its controller.
            if(current && controller) count++;

            current    = NULL;
            controller = false;

            if(count < max && line.length >= 2 && line.text[line.length - 1] == ']')
            {
                current = &bonds[count];
                clear(current);
                current->key_size = 16;

                if(!read_address(trim(line.text + 1, line.length - 2), current->address)) current = NULL;
            }

            continue;
        }

        if(!current) continue;

        size_t equals = 0;

        while(equals < line.length && line.text[equals] != '=') equals++;

        if(equals == line.length) continue;

        take(current, trim(line.text, equals), trim(line.text + equals + 1, line.length - equals - 1), &controller);
    }

    if(current && controller) count++;

    return count;
}

/** Where bt_keys_write() writes. */
typedef struct
{
    char  *out;
    size_t size;
    size_t length;
} writer;

static void put(writer *w, char c)
{
    if(w->length < w->size) w->out[w->length] = c;

    w->length++;
}

static void puts_(writer *w, const char *s)
{
    while(*s) put(w, *s++);
}

static void put_hex(writer *w, const uint8_t *bytes, size_t count, char separator)
{
    static const char digits[] = "0123456789ABCDEF";

    for(size_t i = 0; i < count; i++)
    {
        uint8_t b = bytes[count - 1 - i];

        if(i && separator) put(w, separator);

        put(w, digits[b >> 4]);
        put(w, digits[b & 15]);
    }
}

static void put_number(writer *w, unsigned value)
{
    char   digits[10];
    size_t n = 0;

    do
    {
        digits[n++] = (char)('0' + value % 10);
        value /= 10;
    } while(value);

    while(n) put(w, digits[--n]);
}

static void line_start(writer *w, const char *name)
{
    puts_(w, name);
    put(w, '=');
}

static void line_end(writer *w)
{
    put(w, '\r');
    put(w, '\n');
}

size_t bt_keys_write(const bt_bond *bonds, int count, char *out, size_t size)
{
    writer w = {out, size, 0};

    puts_(&w, "; DOS64's paired Bluetooth devices, written as devices are paired and forgotten.");
    line_end(&w);

    for(int i = 0; i < count; i++)
    {
        const bt_bond *b = &bonds[i];

        line_end(&w);
        put(&w, '[');
        put_hex(&w, b->address, 6, ':');
        put(&w, ']');
        line_end(&w);
        line_start(&w, "AddressType");
        puts_(&w, b->random ? "Random" : "Public");
        line_end(&w);
        line_start(&w, "Controller");
        put_hex(&w, b->controller, 6, ':');
        line_end(&w);

        if(b->name[0])
        {
            line_start(&w, "Name");

            for(const char *c = b->name; *c; c++) put(&w, (unsigned char)*c < ' ' ? '?' : *c);

            line_end(&w);
        }

        line_start(&w, "Kind");
        puts_(&w, bt_kind_name(b->kind));
        line_end(&w);

        if(b->keys & BT_BOND_LINK_KEY)
        {
            line_start(&w, "LinkKey");
            put_hex(&w, b->link_key, 16, 0);
            line_end(&w);
            line_start(&w, "LinkKeyType");
            put_number(&w, b->link_key_type);
            line_end(&w);
        }

        if(b->keys & BT_BOND_LTK)
        {
            uint8_t ediv[2] = {(uint8_t)b->ediv, (uint8_t)(b->ediv >> 8)};

            line_start(&w, "LTK");
            put_hex(&w, b->ltk, 16, 0);
            line_end(&w);
            line_start(&w, "EDIV");
            put_hex(&w, ediv, 2, 0);
            line_end(&w);
            line_start(&w, "Rand");
            put_hex(&w, b->rand, 8, 0);
            line_end(&w);
            line_start(&w, "KeySize");
            put_number(&w, b->key_size);
            line_end(&w);
            line_start(&w, "Authenticated");
            puts_(&w, b->ltk_flags & BT_LTK_AUTHENTICATED ? "Yes" : "No");
            line_end(&w);
            line_start(&w, "SecureConnections");
            puts_(&w, b->ltk_flags & BT_LTK_SECURE ? "Yes" : "No");
            line_end(&w);

            // Only where it is so: the LTK DOS64 gave as the peripheral, which a central encrypts with.
            if(b->ltk_flags & BT_LTK_PERIPHERAL)
            {
                line_start(&w, "PeripheralKey");
                puts_(&w, "Yes");
                line_end(&w);
            }
        }

        if(b->keys & BT_BOND_IRK)
        {
            line_start(&w, "IRK");
            put_hex(&w, b->irk, 16, 0);
            line_end(&w);
        }

        if(b->keys & BT_BOND_IDENTITY)
        {
            line_start(&w, "IdentityAddress");
            put_hex(&w, b->identity, 6, ':');
            line_end(&w);
            line_start(&w, "IdentityAddressType");
            puts_(&w, b->identity_random ? "Random" : "Public");
            line_end(&w);
        }
    }

    return w.length;
}

static bool same(const uint8_t *a, const uint8_t *b, size_t length)
{
    for(size_t i = 0; i < length; i++)
        if(a[i] != b[i]) return false;

    return true;
}

int bt_keys_find(const bt_bond *bonds, int count, const uint8_t *controller, const uint8_t address[6])
{
    for(int i = 0; i < count; i++)
    {
        if(controller && !same(bonds[i].controller, controller, 6)) continue;

        if(same(bonds[i].address, address, 6) ||
           ((bonds[i].keys & BT_BOND_IDENTITY) && same(bonds[i].identity, address, 6)))
            return i;
    }

    return -1;
}

bool bt_address_resolvable(const uint8_t address[6]) { return (address[5] & 0xC0) == 0x40; }

int bt_keys_resolve(const bt_bond *bonds, int count, const uint8_t *controller, const uint8_t address[6])
{
    uint8_t hash[3];

    if(!bt_address_resolvable(address)) return -1;

    for(int i = 0; i < count; i++)
    {
        if(!(bonds[i].keys & BT_BOND_IRK)) continue;

        if(controller && !same(bonds[i].controller, controller, 6)) continue;

        // hash = ah(IRK, prand): the address's lower three bytes, prand its upper three.
        if(smp_ah(bonds[i].irk, address + 3, hash) && same(hash, address, 3)) return i;
    }

    return -1;
}