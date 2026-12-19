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
 * @file serialkeys.c
 * @brief SerialKeys, the access aid that types and moves the mouse from a device on a serial port (D237).
 *
 * A communication aid on a serial port sends what AccessDOS's SerialKeys took: a character types its key, pressed
 * and let go; an escape, a key's name and a period type that key ("<esc>enter."); and an escape, a comma, a command
 * and its arguments separated by commas, and a period, do the rest: hold a key down for the next one, lock and release
 * keys, combine up to five, click, double click, lock and release the mouse's buttons, move the pointer by pixels or
 * to a place, keep a place and go back to it, and change the speed. Three NULs in a row reset SerialKeys to 300 baud;
 * so do three bytes in a row that came with an error, with a long beep, each of which beeps short.
 *
 * Besides AccessDOS's unshifted characters, capitals and shifted symbols type their key with Shift, and carriage
 * return, tab, backspace and space type their keys, as aids send them so. Names are taken in either case.
 */

#include <stddef.h>

#include <kbd/scancode.h>

#include "console/access.h"
#include "console/serialkeys.h"

#define NUL 0x00
#define ESC 0x1B

/** A character's key on the US keyboard, and whether it needs Shift; key 0 for none. */
typedef struct
{
    uint8_t key;
    bool    shift;
} char_key;

/** The keys of the printable characters, 20h to 7Eh. */
static const char_key printable[95] = {
    {0x39, false},
    {0x02,  true},
    {0x28,  true},
    {0x04,  true},
    {0x05,  true},
    {0x06,  true},
    {0x08,  true},
    {0x28, false},
    {0x0A,  true},
    {0x0B,  true},
    {0x09,  true},
    {0x0D,  true},
    {0x33, false},
    {0x0C, false},
    {0x34, false},
    {0x35, false},
    {0x0B, false},
    {0x02, false},
    {0x03, false},
    {0x04, false},
    {0x05, false},
    {0x06, false},
    {0x07, false},
    {0x08, false},
    {0x09, false},
    {0x0A, false},
    {0x27,  true},
    {0x27, false},
    {0x33,  true},
    {0x0D, false},
    {0x34,  true},
    {0x35,  true},
    {0x03,  true},
    {0x1E,  true},
    {0x30,  true},
    {0x2E,  true},
    {0x20,  true},
    {0x12,  true},
    {0x21,  true},
    {0x22,  true},
    {0x23,  true},
    {0x17,  true},
    {0x24,  true},
    {0x25,  true},
    {0x26,  true},
    {0x32,  true},
    {0x31,  true},
    {0x18,  true},
    {0x19,  true},
    {0x10,  true},
    {0x13,  true},
    {0x1F,  true},
    {0x14,  true},
    {0x16,  true},
    {0x2F,  true},
    {0x11,  true},
    {0x2D,  true},
    {0x15,  true},
    {0x2C,  true},
    {0x1A, false},
    {0x2B, false},
    {0x1B, false},
    {0x07,  true},
    {0x0C,  true},
    {0x29, false},
    {0x1E, false},
    {0x30, false},
    {0x2E, false},
    {0x20, false},
    {0x12, false},
    {0x21, false},
    {0x22, false},
    {0x23, false},
    {0x17, false},
    {0x24, false},
    {0x25, false},
    {0x26, false},
    {0x32, false},
    {0x31, false},
    {0x18, false},
    {0x19, false},
    {0x10, false},
    {0x13, false},
    {0x1F, false},
    {0x14, false},
    {0x16, false},
    {0x2F, false},
    {0x11, false},
    {0x2D, false},
    {0x15, false},
    {0x2C, false},
    {0x1A,  true},
    {0x2B,  true},
    {0x1B,  true},
    {0x29,  true},
};

/** AccessDOS's names of keys. */
static const struct
{
    const char *name;
    uint8_t     key;
} names[] = {
    {         "alt",      KEY_LEFT_ALT},
    {   "backspace",              0x0E},
    {        "bksp",              0x0E},
    {      "capslk",     KEY_CAPS_LOCK},
    {    "capslock",     KEY_CAPS_LOCK},
    {       "comma",              0x33},
    {     "control",     KEY_LEFT_CTRL},
    {        "ctrl",     KEY_LEFT_CTRL},
    {         "del", KEY_KEYPAD_PERIOD},
    {      "delete",        KEY_DELETE},
    {      "divide",  KEY_KEYPAD_SLASH},
    {        "down",          KEY_DOWN},
    {         "end",           KEY_END},
    {       "enter",              0x1C},
    {         "esc",              0x01},
    {      "escape",              0x01},
    {          "f1",              0x3B},
    {          "f2",              0x3C},
    {          "f3",              0x3D},
    {          "f4",              0x3E},
    {          "f5",              0x3F},
    {          "f6",              0x40},
    {          "f7",              0x41},
    {          "f8",              0x42},
    {          "f9",              0x43},
    {         "f10",              0x44},
    {         "f11",              0x57},
    {         "f12",              0x58},
    {        "home",          KEY_HOME},
    {         "ins",      KEY_KEYPAD_0},
    {      "insert",        KEY_INSERT},
    {         "kp*",              0x37},
    {         "kp+",   KEY_KEYPAD_PLUS},
    {         "kp-",  KEY_KEYPAD_MINUS},
    {         "kp/",  KEY_KEYPAD_SLASH},
    {         "kp0",      KEY_KEYPAD_0},
    {         "kp1",      KEY_KEYPAD_1},
    {         "kp2",      KEY_KEYPAD_2},
    {         "kp3",      KEY_KEYPAD_3},
    {         "kp4",      KEY_KEYPAD_4},
    {         "kp5",      KEY_KEYPAD_5},
    {         "kp6",      KEY_KEYPAD_6},
    {         "kp7",      KEY_KEYPAD_7},
    {         "kp8",      KEY_KEYPAD_8},
    {         "kp9",      KEY_KEYPAD_9},
    {       "kpdel", KEY_KEYPAD_PERIOD},
    {    "kpdelete", KEY_KEYPAD_PERIOD},
    {    "kpdivide",  KEY_KEYPAD_SLASH},
    {      "kpdown",      KEY_KEYPAD_2},
    {        "kpdp", KEY_KEYPAD_PERIOD},
    {       "kpend",      KEY_KEYPAD_1},
    {     "kpenter",  KEY_KEYPAD_ENTER},
    {      "kphome",      KEY_KEYPAD_7},
    {       "kpins",      KEY_KEYPAD_0},
    {    "kpinsert",      KEY_KEYPAD_0},
    {      "kpleft",      KEY_KEYPAD_4},
    {      "kpmidl",      KEY_KEYPAD_5},
    {     "kpminus",  KEY_KEYPAD_MINUS},
    {  "kppagedown",      KEY_KEYPAD_3},
    {    "kppageup",      KEY_KEYPAD_9},
    {      "kppgdn",      KEY_KEYPAD_3},
    {      "kppgup",      KEY_KEYPAD_9},
    {      "kpplus",   KEY_KEYPAD_PLUS},
    {     "kpright",      KEY_KEYPAD_6},
    {     "kpslash",  KEY_KEYPAD_SLASH},
    {      "kpstar",              0x37},
    {     "kptimes",              0x37},
    {        "kpup",      KEY_KEYPAD_8},
    {        "lalt",      KEY_LEFT_ALT},
    {    "lcontrol",     KEY_LEFT_CTRL},
    {       "lctrl",     KEY_LEFT_CTRL},
    {        "left",          KEY_LEFT},
    {     "leftalt",      KEY_LEFT_ALT},
    { "leftcontrol",     KEY_LEFT_CTRL},
    {    "leftctrl",     KEY_LEFT_CTRL},
    {   "leftshift",    KEY_LEFT_SHIFT},
    {      "lshift",    KEY_LEFT_SHIFT},
    {    "multiply",              0x37},
    {       "numlk",      KEY_NUM_LOCK},
    {     "numlock",      KEY_NUM_LOCK},
    {    "pagedown",     KEY_PAGE_DOWN},
    {      "pageup",       KEY_PAGE_UP},
    {       "pause",         KEY_PAUSE},
    {      "period",              0x34},
    {        "pgdn",     KEY_PAGE_DOWN},
    {        "pgup",       KEY_PAGE_UP},
    {        "ralt",     KEY_RIGHT_ALT},
    {    "rcontrol",    KEY_RIGHT_CTRL},
    {       "rctrl",    KEY_RIGHT_CTRL},
    {         "ret",              0x1C},
    {      "return",              0x1C},
    {       "right",         KEY_RIGHT},
    {    "rightalt",     KEY_RIGHT_ALT},
    {"rightcontrol",    KEY_RIGHT_CTRL},
    {   "rightctrl",    KEY_RIGHT_CTRL},
    {  "rightshift",   KEY_RIGHT_SHIFT},
    {      "rshift",   KEY_RIGHT_SHIFT},
    {      "scroll",   KEY_SCROLL_LOCK},
    {  "scrolllock",   KEY_SCROLL_LOCK},
    {       "shift",    KEY_LEFT_SHIFT},
    {       "space",              0x39},
    {         "tab",              0x0F},
    {       "tilde",              0x29},
    {          "up",            KEY_UP},
};

static const uint32_t speeds[] = {300, 600, 1200, 2400, 4800, 9600};

void serialkeys_init(serialkeys *sk, const serialkeys_outputs *out) { *sk = (serialkeys){.out = *out}; }

static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c; }

/** Whether @p word, of @p length characters, is @p name, in either case. */
static bool is(const char *word, size_t length, const char *name)
{
    size_t i = 0;

    for(; i < length && name[i]; i++)
        if(lower(word[i]) != name[i]) return false;

    return i == length && !name[i];
}

static void key(serialkeys *sk, uint8_t k, bool released)
{
    if(sk->out.key) sk->out.key(sk->out.context, k, released);
}

static void beep(serialkeys *sk, bool reset)
{
    if(sk->out.sound) sk->out.sound(sk->out.context, reset);
}

static void buttons(serialkeys *sk, uint8_t extra)
{
    if(sk->out.mouse_buttons) sk->out.mouse_buttons(sk->out.context, (uint8_t)(sk->mouse_locked | extra));
}

/** The key of a name, or of a single character; 0 for none. */
static uint8_t key_named(const char *word, size_t length)
{
    for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if(is(word, length, names[i].name)) return names[i].key;

    if(length == 1 && word[0] >= 0x20 && word[0] < 0x7F && !printable[word[0] - 0x20].shift)
        return printable[word[0] - 0x20].key;

    return 0;
}

/** The keys hold pressed go up, after the key they were for. */
static void release_held(serialkeys *sk)
{
    while(sk->held_count) key(sk, sk->held[--sk->held_count], true);
}

/** A key pressed and let go, then those held for it. */
static void type(serialkeys *sk, uint8_t k, bool shift)
{
    if(shift) key(sk, KEY_LEFT_SHIFT, false);

    key(sk, k, false);
    key(sk, k, true);

    if(shift) key(sk, KEY_LEFT_SHIFT, true);

    release_held(sk);
}

void serialkeys_reset(serialkeys *sk)
{
    release_held(sk);

    while(sk->locked_count) key(sk, sk->locked[--sk->locked_count], true);

    if(sk->mouse_locked)
    {
        sk->mouse_locked = 0;
        buttons(sk, 0);
    }

    sk->length  = 0;
    sk->escaped = false;
    sk->nuls    = 0;
    sk->errors  = 0;

    if(sk->out.baud) sk->out.baud(sk->out.context, SERIALKEYS_BAUD);
}

/** A signed number, the + optional; false when it is none. */
static bool number(const char *word, size_t length, int32_t *value)
{
    size_t  i        = 0;
    bool    negative = false;
    int64_t n        = 0;

    if(i < length && (word[i] == '+' || word[i] == '-')) negative = word[i++] == '-';

    if(i == length) return false;

    for(; i < length; i++)
    {
        if(word[i] < '0' || word[i] > '9' || n > 100000) return false;

        n = n * 10 + (word[i] - '0');
    }

    *value = (int32_t)(negative ? -n : n);
    return true;
}

/** The buttons the words name, left and right; 0 when one is neither. */
static uint8_t mouse_buttons(const char *const *words, const size_t *lengths, unsigned count)
{
    uint8_t b = 0;

    for(unsigned i = 0; i < count; i++)
        if(is(words[i], lengths[i], "left"))
            b |= ACCESS_MOUSE_LEFT;
        else if(is(words[i], lengths[i], "right"))
            b |= ACCESS_MOUSE_RIGHT;
        else
            return 0;

    return b;
}

/** A command and its arguments; false for one that is not known or whose arguments are wrong. */
static bool command(serialkeys *sk, const char *const *w, const size_t *n, unsigned count)
{
    const char *const *args  = w + 1;
    const size_t      *alen  = n + 1;
    unsigned           nargs = count - 1;
    int32_t            x, y;

    if(is(w[0], n[0], "hold") || is(w[0], n[0], "lock"))
    {
        uint8_t k    = nargs == 1 ? key_named(args[0], alen[0]) : 0;
        bool    hold = is(w[0], n[0], "hold");

        if(!k || (hold ? sk->held_count : sk->locked_count) == SERIALKEYS_KEYS) return false;

        key(sk, k, false);

        if(hold)
            sk->held[sk->held_count++] = k;
        else
            sk->locked[sk->locked_count++] = k;

        return true;
    }

    if(is(w[0], n[0], "rel") && !nargs)
    {
        while(sk->locked_count) key(sk, sk->locked[--sk->locked_count], true);

        return true;
    }

    if(is(w[0], n[0], "combine"))
    {
        uint8_t keys[5];

        if(!nargs || nargs > 5) return false;

        for(unsigned i = 0; i < nargs; i++)
            if(!(keys[i] = key_named(args[i], alen[i]))) return false;

        for(unsigned i = 0; i < nargs; i++) key(sk, keys[i], false);

        for(unsigned i = nargs; i-- > 0;) key(sk, keys[i], true);

        release_held(sk);
        return true;
    }

    if(is(w[0], n[0], "click") || is(w[0], n[0], "dblclick"))
    {
        uint8_t b = nargs ? mouse_buttons(args, alen, nargs) : 0;

        if(!b) return false;

        for(int i = is(w[0], n[0], "click") ? 1 : 2; i > 0; i--)
        {
            buttons(sk, b);
            buttons(sk, 0);
        }

        return true;
    }

    if(is(w[0], n[0], "moulock"))
    {
        uint8_t b = nargs ? mouse_buttons(args, alen, nargs) : 0;

        if(!b) return false;

        sk->mouse_locked |= b;
        buttons(sk, 0);
        return true;
    }

    if(is(w[0], n[0], "mourel") && !nargs)
    {
        sk->mouse_locked = 0;
        buttons(sk, 0);
        return true;
    }

    if((is(w[0], n[0], "move") || is(w[0], n[0], "goto")) && nargs == 2 && number(args[0], alen[0], &x) &&
       number(args[1], alen[1], &y))
    {
        if(is(w[0], n[0], "move"))
        {
            if(sk->out.mouse_move) sk->out.mouse_move(sk->out.context, x, y);
        }
        else if(x >= 0 && y >= 0 && sk->out.mouse_goto)
            sk->out.mouse_goto(sk->out.context, x, y);

        return true;
    }

    if(is(w[0], n[0], "moureset") && !nargs)
    {
        sk->mouse_locked = 0;
        buttons(sk, 0);

        if(sk->out.mouse_goto) sk->out.mouse_goto(sk->out.context, 0, 0);

        return true;
    }

    if(is(w[0], n[0], "mouanchor") && !nargs)
    {
        if(sk->out.mouse_anchor) sk->out.mouse_anchor(sk->out.context);

        return true;
    }

    if(is(w[0], n[0], "baudrate") && nargs == 1 && number(args[0], alen[0], &x))
    {
        for(size_t i = 0; i < sizeof(speeds) / sizeof(speeds[0]); i++)
            if((uint32_t)x == speeds[i])
            {
                if(sk->out.baud) sk->out.baud(sk->out.context, speeds[i]);

                return true;
            }

        return false;
    }

    return false;
}

/** A sequence between the escape and the period: a key's name, or commas and a command. */
static void sequence(serialkeys *sk)
{
    const char *w[8];
    size_t      n[8];
    unsigned    count = 0;
    size_t      at    = sk->sequence[0] == ',' ? 1 : 0;

    // The words between the commas.
    while(at <= sk->length && count < 8)
    {
        size_t end = at;

        while(end < sk->length && sk->sequence[end] != ',') end++;

        w[count]   = sk->sequence + at;
        n[count++] = end - at;
        at         = end + 1;
    }

    // A single word is a command without arguments, or a key's name.
    bool ok = count && n[0] && command(sk, w, n, count);

    if(!ok && count == 1 && n[0])
    {
        uint8_t k = key_named(w[0], n[0]);

        ok = k != 0;

        if(ok) type(sk, k, false);
    }

    // Whatever SerialKeys cannot make out beeps, so that the aid's user knows.
    if(!ok) beep(sk, false);
}

void serialkeys_byte(serialkeys *sk, uint8_t byte, bool error)
{
    // Three bytes in a row with errors reset it to 300 baud, the speed the aid is told to go back to.
    if(error)
    {
        if(++sk->errors >= 3)
        {
            serialkeys_reset(sk);
            beep(sk, true);
        }
        else
            beep(sk, false);

        return;
    }

    sk->errors = 0;

    if(byte == NUL)
    {
        if(++sk->nuls >= 3) serialkeys_reset(sk);

        return;
    }

    sk->nuls = 0;

    if(byte == ESC)
    {
        sk->escaped = true;
        sk->length  = 0;
        return;
    }

    if(sk->escaped)
    {
        if(byte != '.')
        {
            if(sk->length < SERIALKEYS_SEQUENCE) sk->sequence[sk->length++] = (char)byte;

            return;
        }

        sk->escaped = false;

        if(sk->length < SERIALKEYS_SEQUENCE)
            sequence(sk);
        else
            beep(sk, false);

        sk->length = 0;
        return;
    }

    switch(byte)
    {
        case '\r':
            type(sk, 0x1C, false);
            return;
        case '\t':
            type(sk, 0x0F, false);
            return;
        case '\b':
            type(sk, 0x0E, false);
            return;
        case '\n':
            return;  // After a carriage return, which typed Enter.
        default:
            break;
    }

    if(byte >= 0x20 && byte < 0x7F) type(sk, printable[byte - 0x20].key, printable[byte - 0x20].shift);
}