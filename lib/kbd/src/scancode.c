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
 * @file scancode.c
 * @brief Decoding PC keyboard scan codes into key events.
 *
 * Set 2 is translated to set 1 the way the 8042 keyboard controller does it, then decoded as set 1.
 */

#include <kbd/scancode.h>

/// Scan code set 2 to set 1, for the codes that exist. Codes only sent after E0 (the Windows keys, Menu and the
/// ACPI power keys) are included too; the E0 prefix carries over. The Japanese and Brazilian ABNT keyboards' keys
/// beyond F12 are those the 8042 translates: Hiragana/Katakana 13h (70h), Ro and ABNT's slash 51h (73h), Henkan 64h
/// (79h), Muhenkan 67h (7Bh), Yen 6Ah (7Dh) and ABNT's keypad separator 6Dh (7Eh).
static const uint8_t set2_to_set1[0x85] = {
    [0x01] = 0x43, [0x03] = 0x3F, [0x04] = 0x3D, [0x05] = 0x3B, [0x06] = 0x3C, [0x07] = 0x58, [0x09] = 0x44,
    [0x0A] = 0x42, [0x0B] = 0x40, [0x0C] = 0x3E, [0x0D] = 0x0F, [0x0E] = 0x29, [0x11] = 0x38, [0x12] = 0x2A,
    [0x13] = 0x70, [0x14] = 0x1D, [0x15] = 0x10, [0x16] = 0x02, [0x1A] = 0x2C, [0x1B] = 0x1F, [0x1C] = 0x1E,
    [0x1D] = 0x11, [0x1E] = 0x03, [0x1F] = 0x5B, [0x21] = 0x2E, [0x22] = 0x2D, [0x23] = 0x20, [0x24] = 0x12,
    [0x25] = 0x05, [0x26] = 0x04, [0x27] = 0x5C, [0x29] = 0x39, [0x2A] = 0x2F, [0x2B] = 0x21, [0x2C] = 0x14,
    [0x2D] = 0x13, [0x2E] = 0x06, [0x2F] = 0x5D, [0x31] = 0x31, [0x32] = 0x30, [0x33] = 0x23, [0x34] = 0x22,
    [0x35] = 0x15, [0x36] = 0x07, [0x37] = 0x5E, [0x3A] = 0x32, [0x3B] = 0x24, [0x3C] = 0x16, [0x3D] = 0x08,
    [0x3E] = 0x09, [0x3F] = 0x5F, [0x41] = 0x33, [0x42] = 0x25, [0x43] = 0x17, [0x44] = 0x18, [0x45] = 0x0B,
    [0x46] = 0x0A, [0x49] = 0x34, [0x4A] = 0x35, [0x4B] = 0x26, [0x4C] = 0x27, [0x4D] = 0x19, [0x4E] = 0x0C,
    [0x51] = 0x73, [0x52] = 0x28, [0x54] = 0x1A, [0x55] = 0x0D, [0x58] = 0x3A, [0x59] = 0x36, [0x5A] = 0x1C,
    [0x5B] = 0x1B, [0x5D] = 0x2B, [0x5E] = 0x63, [0x61] = 0x56, [0x64] = 0x79, [0x66] = 0x0E, [0x67] = 0x7B,
    [0x69] = 0x4F, [0x6A] = 0x7D, [0x6B] = 0x4B, [0x6C] = 0x47, [0x6D] = 0x7E, [0x70] = 0x52, [0x71] = 0x53,
    [0x72] = 0x50, [0x73] = 0x4C, [0x74] = 0x4D, [0x75] = 0x48, [0x76] = 0x01, [0x77] = 0x45, [0x78] = 0x57,
    [0x79] = 0x4E, [0x7A] = 0x51, [0x7B] = 0x4A, [0x7C] = 0x37, [0x7D] = 0x49, [0x7E] = 0x46, [0x83] = 0x41,
    [0x84] = 0x54,
};

bool kbd_decode_set1(kbd_decoder *d, uint8_t byte, kbd_event *event)
{
    // Pause sends E1 1D 45 E1 9D C5 and no release; it is reported once, as a press.
    if(d->skip)
    {
        d->skip--;
        return false;
    }

    if(byte == 0xE0 || byte == 0xE1)
    {
        if(byte == 0xE1)
        {
            d->prefix       = 0;
            d->skip         = 5;
            event->key      = KEY_PAUSE;
            event->released = false;
            return true;
        }

        d->prefix = byte;
        return false;
    }

    // Keyboard answers and errors are not keys. 0xAA, the self test answer, is also the left Shift release, which
    // matters more, and so are 0xFD and 0xFE, the releases of the Yen key and the ABNT keypad's separator, as the
    // keyboard driver takes the answers to its own commands before they get here.
    if(byte == 0x00 || byte == 0xEE || byte == 0xFA || byte == 0xFC || byte == 0xFF)
    {
        d->prefix = 0;
        return false;
    }

    bool    extended = d->prefix == 0xE0;
    uint8_t code     = byte & 0x7F;

    d->prefix = 0;

    // Keyboards wrap some extended keys in fake shift presses and releases; they mean nothing.
    if(extended && (code == 0x2A || code == 0x36)) return false;

    event->key      = (uint8_t)(code | (extended ? KEY_EXTENDED : 0));
    event->released = byte & 0x80;

    return true;
}

bool kbd_decode_set2(kbd_decoder *d, uint8_t byte, kbd_event *event)
{
    if(d->skip)
    {
        d->skip--;
        return false;
    }

    switch(byte)
    {
        case 0xE1:  // Pause: E1 14 77 E1 F0 14 F0 77
            d->prefix       = 0;
            d->release      = false;
            d->skip         = 7;
            event->key      = KEY_PAUSE;
            event->released = false;
            return true;
        case 0xE0:
            d->prefix = 0xE0;
            return false;
        case 0xF0:
            d->release = true;
            return false;
        default:
            break;
    }

    bool extended = d->prefix == 0xE0;
    bool release  = d->release;

    d->prefix  = 0;
    d->release = false;

    if(byte >= sizeof(set2_to_set1) || !set2_to_set1[byte]) return false;

    uint8_t code = set2_to_set1[byte];

    if(extended && (code == 0x2A || code == 0x36)) return false;

    event->key      = (uint8_t)(code | (extended ? KEY_EXTENDED : 0));
    event->released = release;

    return true;
}