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
 * @file keys.h
 * @brief 4DOS key names: [Prefix-]Keyname, and key codes.
 *
 * The prefixes are Alt (A to Z, 0 to 9, F1 to F12, Bksp), Ctrl (A to Z, F1 to F12, Tab, Bksp, Enter and the cursor
 * keys) and Shift (F1 to F12, Tab); the names are A to Z, 0 to 9, F1 to F12, Esc, Bksp, Tab, Enter, Up, Down, Left,
 * Right, PgUp, PgDn, Home, End, Ins and Del. A number gives a character by its code, and @ and a number a key by its
 * scan code. A key's 4DOS code is its character, or 256 plus its scan code for keys without one, which INKEY shows as
 * @ and the scan code; its word is what the BIOS keeps: scan code << 8 | character.
 */

#ifndef DOS64_SHELL_KEYS_H
#define DOS64_SHELL_KEYS_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SHELL_KEY_EXTENDED 256  ///< Codes from here are keys without a character: 256 plus the scan code.

    typedef struct
    {
        unsigned code;  ///< The character, or SHELL_KEY_EXTENDED + scan code.
        unsigned word;  ///< Scan code << 8 | character.
    } shell_key;

    /** Reads a key name or code at the start of @p text; @p used gets its length. False when there is none. */
    bool shell_key_parse(const char *text, shell_key *key, size_t *used);

    /** The key a keyboard gave: a character, or 0 and @p scan. */
    shell_key shell_key_typed(unsigned character, unsigned scan);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SHELL_KEYS_H