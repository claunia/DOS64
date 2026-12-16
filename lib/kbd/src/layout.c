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
 * @file layout.c
 * @brief Translating keys to characters and BIOS key codes.
 *
 * The codes follow the IBM enhanced keyboard BIOS (INT 16h functions 10h and 11h).
 */

#include <kbd/layout.h>

#define LETTER(lower) {lower, (uint8_t)((lower) - 'a' + 'A'), 0, KBD_KEY_CAPS}

const kbd_layout kbd_layout_us = {
    .name       = "US",
    .has_alt_gr = false,
    .keys =
        {
               [0x01] = {0x1B, 0x1B, 0, 0}, [0x02] = {'1', '!', 0, 0},   [0x03] = {'2', '@', 0, 0},
               [0x04] = {'3', '#', 0, 0},   [0x05] = {'4', '$', 0, 0},   [0x06] = {'5', '%', 0, 0},
               [0x07] = {'6', '^', 0, 0},   [0x08] = {'7', '&', 0, 0},   [0x09] = {'8', '*', 0, 0},
               [0x0A] = {'9', '(', 0, 0},   [0x0B] = {'0', ')', 0, 0},   [0x0C] = {'-', '_', 0, 0},
               [0x0D] = {'=', '+', 0, 0},   [0x0E] = {0x08, 0x08, 0, 0}, [0x0F] = {0x09, 0, 0, 0},
               [0x10] = LETTER('q'),        [0x11] = LETTER('w'),        [0x12] = LETTER('e'),
               [0x13] = LETTER('r'),        [0x14] = LETTER('t'),        [0x15] = LETTER('y'),
               [0x16] = LETTER('u'),        [0x17] = LETTER('i'),        [0x18] = LETTER('o'),
               [0x19] = LETTER('p'),        [0x1A] = {'[', '{', 0, 0},   [0x1B] = {']', '}', 0, 0},
               [0x1C] = {0x0D, 0x0D, 0, 0}, [0x1E] = LETTER('a'),        [0x1F] = LETTER('s'),
               [0x20] = LETTER('d'),        [0x21] = LETTER('f'),        [0x22] = LETTER('g'),
               [0x23] = LETTER('h'),        [0x24] = LETTER('j'),        [0x25] = LETTER('k'),
               [0x26] = LETTER('l'),        [0x27] = {';', ':', 0, 0},   [0x28] = {'\'', '"', 0, 0},
               [0x29] = {'`', '~', 0, 0},   [0x2B] = {'\\', '|', 0, 0},  [0x2C] = LETTER('z'),
               [0x2D] = LETTER('x'),        [0x2E] = LETTER('c'),        [0x2F] = LETTER('v'),
               [0x30] = LETTER('b'),        [0x31] = LETTER('n'),        [0x32] = LETTER('m'),
               [0x33] = {',', '<', 0, 0},   [0x34] = {'.', '>', 0, 0},   [0x35] = {'/', '?', 0, 0},
               [0x39] = {' ', ' ', 0, 0},   [0x56] = {'\\', '|', 0, 0},
               },
};

static uint16_t word(uint8_t scan, uint8_t ascii) { return (uint16_t)(scan << 8 | ascii); }

/** F1 to F12 with each modifier. */
static uint16_t function_key(uint8_t code, bool shift, bool ctrl, bool alt)
{
    if(code >= KEY_F1 && code <= KEY_F10)
    {
        uint8_t n = code - KEY_F1;

        return word(alt ? 0x68 + n : ctrl ? 0x5E + n : shift ? 0x54 + n : code, 0);
    }

    uint8_t n = code == KEY_F11 ? 0 : 1;

    return word(alt ? 0x8B + n : ctrl ? 0x89 + n : shift ? 0x87 + n : 0x85 + n, 0);
}

/// Navigation keys: Ctrl and Alt scan codes, and the keypad digit.
typedef struct
{
    uint8_t ctrl;
    uint8_t alt;
    char    digit;
} navigation;

static const navigation navigation_keys[0x54] = {
    [0x47] = {0x77, 0x97, '7'},
      [0x48] = {0x8D, 0x98, '8'},
      [0x49] = {0x84, 0x99, '9'},
      [0x4B] = {0x73, 0x9B, '4'},
    [0x4C] = {0x8F, 0x00, '5'},
      [0x4D] = {0x74, 0x9D, '6'},
      [0x4F] = {0x75, 0x9F, '1'},
      [0x50] = {0x91, 0xA0, '2'},
    [0x51] = {0x76, 0xA1, '3'},
      [0x52] = {0x92, 0xA2, '0'},
      [0x53] = {0x93, 0xA3, '.'},
};

static bool is_navigation(uint8_t code) { return code >= 0x47 && code <= 0x53 && navigation_keys[code].digit; }

/** The keypad when Num Lock and Shift say digits; otherwise its navigation keys. */
static uint16_t keypad_key(const kbd_layout *layout, uint8_t code, uint32_t flags, bool shift, bool ctrl, bool alt)
{
    switch(code)
    {
        case 0x37:
            return alt ? word(0x37, 0) : ctrl ? word(0x96, 0) : word(0x37, '*');
        case KEY_KEYPAD_MINUS:
            return alt ? word(0x4A, 0) : ctrl ? word(0x8E, 0) : word(0x4A, '-');
        case KEY_KEYPAD_PLUS:
            return alt ? word(0x4E, 0) : ctrl ? word(0x90, 0) : word(0x4E, '+');
        default:
            break;
    }

    // Alt with keypad digits enters a character code; the keyboard driver collects those.
    if(alt) return 0;

    if(ctrl) return word(navigation_keys[code].ctrl, 0);

    if(((flags & KBD_NUM_LOCK) != 0) != shift)
        return word(code, code == 0x53 && layout->decimal ? layout->decimal : (uint8_t)navigation_keys[code].digit);

    return word(code, 0);
}

/** Keys sent with an E0 prefix: the grey navigation keys, keypad Enter and keypad slash. */
static uint16_t extended_key(uint8_t code, bool ctrl, bool alt)
{
    switch(code)
    {
        case 0x1C:
            return alt ? word(0xA6, 0) : ctrl ? word(0x1C, 0x0A) : word(0xE0, 0x0D);
        case 0x35:
            return alt ? word(0xA4, 0) : ctrl ? word(0x95, 0) : word(0xE0, '/');
        default:
            break;
    }

    if(!is_navigation(code) || code == 0x4C) return 0;

    if(alt) return word(navigation_keys[code].alt, 0);
    if(ctrl) return word(navigation_keys[code].ctrl, 0xE0);

    return word(code, 0xE0);
}

/** The scan code programs see for a typing key: its own, or the one the layout gives it. */
static uint8_t scan_of(const kbd_layout *layout, uint8_t code)
{ return layout->keys[code].scan ? layout->keys[code].scan : code; }

/** Ctrl with a typing key: control characters where ASCII has them. */
static uint16_t ctrl_key(const kbd_layout *layout, uint8_t code)
{
    switch(code)
    {
        case KEY_ESCAPE:
            return word(code, 0x1B);
        case KEY_BACKSPACE:
            return word(code, 0x7F);
        case KEY_TAB:
            return word(0x94, 0);
        case KEY_ENTER:
            return word(code, 0x0A);
        case 0x03:  // 2
            return word(code, 0);
        case 0x07:  // 6
            return word(code, 0x1E);
        case 0x0C:  // -
            return word(code, 0x1F);
        case KEY_SPACE:
            return word(code, ' ');
        default:
            break;
    }

    uint16_t c    = layout->keys[code].normal;
    uint8_t  scan = scan_of(layout, code);

    if(c >= 'a' && c <= 'z') return word(scan, c & 0x1F);
    if(c == '[' || c == ']' || c == '\\') return word(scan, c & 0x1F);

    return 0;
}

/** Alt with a typing key: no character, and the top row has scan codes of its own. */
static uint16_t alt_key(const kbd_layout *layout, uint8_t code)
{
    if(code >= 0x02 && code <= 0x0D) return word(0x76 + code, 0);
    if(code == KEY_TAB) return word(0xA5, 0);
    if(code == KEY_SPACE) return word(code, ' ');

    return layout->keys[code].normal ? word(scan_of(layout, code), 0) : 0;
}

/**
 * What a typing key gives with Shift, Caps Lock and AltGr: a character, a dead key or 0; and in @p scan the scan code
 * the layout gives that character, or 0.
 */
static uint16_t plane_char(const kbd_layout *layout, uint8_t code, uint32_t flags, bool alt_gr, uint8_t *scan)
{
    const kbd_key_chars *k     = &layout->keys[code];
    bool                 shift = flags & KBD_SHIFT;
    unsigned             column;

    if(alt_gr)
        column = shift ? 3 : 2;
    else
        column = shift != ((flags & KBD_CAPS_LOCK) && (k->flags & KBD_KEY_CAPS)) ? 1 : 0;

    if(scan) *scan = k->scans[column];

    switch(column)
    {
        case 0:
            return k->normal;
        case 1:
            return k->shifted;
        case 2:
            return k->alt_gr;
        default:
            return k->shift_alt_gr;
    }
}

/** The key word of a character the layout gives, with its own scan code or the key's; 0 gives the scan code alone. */
static uint16_t char_word(const kbd_layout *layout, uint8_t code, uint16_t c, uint8_t scan)
{
    if(c >= KBD_DEAD_KEY || (!c && !scan)) return 0;

    return word(scan ? scan : scan_of(layout, code), (uint8_t)c);
}

/** True for the keys whose characters come from the layout, not from the BIOS's fixed tables. */
static bool typing_key(uint8_t key)
{
    uint8_t code = key & ~KEY_EXTENDED;

    if((key & KEY_EXTENDED) || code >= KBD_LAYOUT_KEYS) return false;
    if((code >= KEY_F1 && code <= KEY_F10) || code == KEY_F11 || code == KEY_F12) return false;

    return code != 0x37 && code != KEY_KEYPAD_MINUS && code != KEY_KEYPAD_PLUS && !is_navigation(code);
}

/** True for the keys a layout's planes may give characters to: every key it describes but the function keys. */
static bool layout_key(uint8_t key)
{
    uint8_t code = key & ~KEY_EXTENDED;

    if((key & KEY_EXTENDED) || code >= KBD_LAYOUT_KEYS) return false;

    return !(code >= KEY_F1 && code <= KEY_F10) && code != KEY_F11 && code != KEY_F12;
}

/** The shift state as kbd_plane conditions. */
static uint16_t plane_state(uint32_t flags)
{
    static const struct
    {
        uint32_t flag;
        uint16_t plane;
    } map[] = {
        {    KBD_RIGHT_SHIFT, KBD_PLANE_RIGHT_SHIFT | KBD_PLANE_SHIFT},
        {     KBD_LEFT_SHIFT,  KBD_PLANE_LEFT_SHIFT | KBD_PLANE_SHIFT},
        {           KBD_CTRL,                          KBD_PLANE_CTRL},
        {            KBD_ALT,                           KBD_PLANE_ALT},
        {    KBD_SCROLL_LOCK,                   KBD_PLANE_SCROLL_LOCK},
        {       KBD_NUM_LOCK,                      KBD_PLANE_NUM_LOCK},
        {      KBD_CAPS_LOCK,                     KBD_PLANE_CAPS_LOCK},
        { KBD_LEFT_CTRL_DOWN,                     KBD_PLANE_LEFT_CTRL},
        {KBD_RIGHT_CTRL_DOWN,                    KBD_PLANE_RIGHT_CTRL},
        {  KBD_LEFT_ALT_DOWN,                      KBD_PLANE_LEFT_ALT},
        { KBD_RIGHT_ALT_DOWN,                        KBD_PLANE_ALT_GR},
    };

    uint16_t state = 0;

    for(unsigned i = 0; i < sizeof(map) / sizeof(map[0]); i++)
        if(flags & map[i].flag) state |= map[i].plane;

    return state;
}

/**
 * The layout's plane for the shift state, or -1 when no plane is for it: Shift alone or nothing, locks no plane
 * mentions and no user flag keep the normal and shifted characters, as with FreeDOS's KEYB, and so does a shift state
 * no plane matches.
 */
static int plane_of(const kbd_layout *layout, uint32_t flags)
{
    uint16_t state = plane_state(flags), locks = 0;
    uint8_t  user = (uint8_t)(flags >> KBD_USER_FLAGS_SHIFT);

    for(unsigned p = 0; p < layout->plane_count && p < KBD_PLANES_MAX; p++)
        locks |= (layout->planes[p].required | layout->planes[p].forbidden) & KBD_PLANE_LOCKS;

    if(!user && !(state & (KBD_PLANE_CTRL | KBD_PLANE_ALT | locks))) return -1;

    for(unsigned p = 0; p < layout->plane_count && p < KBD_PLANES_MAX; p++)
    {
        const kbd_plane *plane = &layout->planes[p];

        if((state & plane->required) == plane->required && !(state & plane->forbidden) &&
           (user & plane->user_required) == plane->user_required && !(user & plane->user_forbidden))
            return (int)p;
    }

    return -1;
}

/**
 * What a key gives in the layout's plane for the shift state, or KBD_COMMAND_DEFAULT when no plane is for it; and in
 * @p scan, when not NULL, the scan code the plane gives it, or 0.
 */
static uint16_t plane_value(const kbd_layout *layout, uint8_t key, uint32_t flags, uint8_t *scan)
{
    if(scan) *scan = 0;

    if(!layout->plane_count || !layout_key(key)) return KBD_COMMAND_DEFAULT;

    int plane = plane_of(layout, flags);

    if(plane < 0) return KBD_COMMAND_DEFAULT;

    if(scan) *scan = layout->plane_scans[key][plane];

    return layout->plane_chars[key][plane];
}

int kbd_dead_key(const kbd_layout *layout, uint8_t key, uint32_t flags)
{
    uint16_t value = plane_value(layout, key, flags, NULL);

    if(value != KBD_COMMAND_DEFAULT)
        return value >= KBD_DEAD_KEY && value - KBD_DEAD_KEY < layout->dead_count ? value - KBD_DEAD_KEY : -1;

    bool alt_gr = layout->has_alt_gr && (flags & KBD_RIGHT_ALT_DOWN);
    bool alt    = alt_gr ? flags & KBD_LEFT_ALT_DOWN : flags & KBD_ALT;

    if(!typing_key(key) || alt || (flags & KBD_CTRL)) return -1;

    uint16_t c = plane_char(layout, key, flags, alt_gr, NULL);

    return c >= KBD_DEAD_KEY && c - KBD_DEAD_KEY < layout->dead_count ? c - KBD_DEAD_KEY : -1;
}

bool kbd_compose(const kbd_layout *layout, int dead, uint8_t base, uint8_t *result)
{
    if(dead < 0 || dead >= layout->dead_count) return false;

    const kbd_dead *d = &layout->dead[dead];

    if(base == ' ')
    {
        *result = d->character;
        return d->character != 0;
    }

    for(unsigned i = d->first; i < (unsigned)d->first + d->count && i < layout->pair_count; i++)
        if(layout->pairs[i].base == base)
        {
            *result = layout->pairs[i].result;
            return true;
        }

    return false;
}

int kbd_string_key(const kbd_layout *layout, uint8_t key, uint32_t flags)
{
    uint16_t value = plane_value(layout, key, flags, NULL);

    if(value == KBD_COMMAND_DEFAULT)
    {
        bool alt_gr = layout->has_alt_gr && (flags & KBD_RIGHT_ALT_DOWN);
        bool alt    = alt_gr ? flags & KBD_LEFT_ALT_DOWN : flags & KBD_ALT;

        if(!typing_key(key) || alt || (flags & KBD_CTRL)) return -1;

        value = plane_char(layout, key, flags, alt_gr, NULL);
    }

    return value >= KBD_STRING && value < KBD_COMMAND && value - KBD_STRING < layout->string_count ? value - KBD_STRING
                                                                                                   : -1;
}

size_t kbd_string(const kbd_layout *layout, int index, const uint8_t **chars)
{
    if(index < 0 || index >= layout->string_count || index >= KBD_STRINGS_MAX) return 0;

    unsigned first = layout->string_first[index], end = layout->string_first[index + 1];

    if(first > end || end > KBD_STRING_CHARS_MAX) return 0;

    *chars = layout->string_chars + first;

    return end - first;
}

/** A plane value's command that the keyboard driver carries out: a layer or a user flag; or -1. */
static int command_of(uint16_t value)
{
    if(value >= KBD_COMMAND + KBD_COMMAND_LAYER && value < KBD_COMMAND + KBD_COMMAND_LAYER + KBD_LAYERS_MAX)
        return value - KBD_COMMAND;

    return value >= KBD_COMMAND + 180 && value <= KBD_COMMAND + 195 ? value - KBD_COMMAND : -1;
}

int kbd_command_key(const kbd_layout *layout, uint8_t key, uint32_t flags)
{ return command_of(plane_value(layout, key, flags, NULL)); }

bool kbd_layout_takes(const kbd_layout *layout, uint8_t key, uint32_t flags)
{
    if(plane_value(layout, key, flags, NULL) != KBD_COMMAND_DEFAULT) return true;

    bool alt_gr = layout->has_alt_gr && (flags & KBD_RIGHT_ALT_DOWN);
    bool alt    = alt_gr ? flags & KBD_LEFT_ALT_DOWN : flags & KBD_ALT;

    if(!typing_key(key) || alt || (flags & KBD_CTRL)) return false;

    uint8_t  scan;
    uint16_t c = plane_char(layout, key, flags, alt_gr, &scan);

    return c || scan;
}

uint16_t kbd_release_key(const kbd_layout *layout, uint8_t key, uint32_t flags, int *command)
{
    *command = -1;

    for(unsigned r = 0; r < layout->release_count && r < KBD_RELEASES_MAX; r++)
    {
        const kbd_release *release = &layout->releases[r];

        if(release->key != key) continue;

        int      plane  = layout->plane_count ? plane_of(layout, flags) : -1;
        unsigned column = plane >= 0 ? 2 + (unsigned)plane : (flags & KBD_SHIFT) ? 1 : 0;
        uint16_t value  = release->values[column];

        if(value >= KBD_COMMAND)
        {
            *command = command_of(value);
            return 0;
        }

        return value < KBD_DEAD_KEY ? word(release->scans[column] ? release->scans[column] : key, (uint8_t)value) : 0;
    }

    return 0;
}

uint32_t kbd_user_flags(uint32_t flags, int command)
{
    if(command >= 180 && command <= 187) return flags & ~(1U << (KBD_USER_FLAGS_SHIFT + command - 180));
    if(command >= 188 && command <= 195) return flags | 1U << (KBD_USER_FLAGS_SHIFT + command - 188);

    return flags;
}

uint16_t kbd_translate(const kbd_layout *layout, uint8_t key, uint32_t flags)
{
    bool    shift  = flags & KBD_SHIFT;
    bool    ctrl   = flags & KBD_CTRL;
    bool    alt    = flags & KBD_ALT;
    bool    alt_gr = layout->has_alt_gr && (flags & KBD_RIGHT_ALT_DOWN);
    uint8_t code   = key & ~KEY_EXTENDED;

    // AltGr is a shift for a third character, not Alt.
    if(alt_gr) alt = flags & KBD_LEFT_ALT_DOWN;

    if(key & KEY_EXTENDED) return extended_key(code, ctrl, alt);

    // A plane of the layout: a character, a character 0 that makes Alt's key code, or nothing.
    uint8_t  scan;
    uint16_t value = plane_value(layout, key, flags, &scan);

    if(value != KBD_COMMAND_DEFAULT)
    {
        if(value >= KBD_DEAD_KEY) return 0;

        uint16_t alt_word = value || !alt || scan ? 0 : alt_key(layout, code);

        return alt_word ? alt_word : word(scan ? scan : scan_of(layout, code), (uint8_t)value);
    }

    if(code >= KBD_LAYOUT_KEYS) return 0;

    if((code >= KEY_F1 && code <= KEY_F10) || code == KEY_F11 || code == KEY_F12)
        return function_key(code, shift, ctrl, alt);

    if(code == 0x37 || code == KEY_KEYPAD_MINUS || code == KEY_KEYPAD_PLUS || is_navigation(code))
        return keypad_key(layout, code, flags, shift, ctrl, alt);

    if(alt_gr && !ctrl)
    {
        uint16_t c = plane_char(layout, code, flags, true, &scan);

        return char_word(layout, code, c, scan);
    }

    if(alt) return alt_key(layout, code);
    if(ctrl) return ctrl_key(layout, code);

    if(code == KEY_TAB && shift) return word(code, 0);

    uint16_t c = plane_char(layout, code, flags, false, &scan);

    return char_word(layout, code, c, scan);
}