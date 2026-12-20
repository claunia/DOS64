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
 * @brief Shows the key events of key event mode (D252) on AUX, a line for each, until Esc is released: the key, what
 * happened to it, the key word it gave and the shift state after it. Its exit code is the number of events it saw.
 */

#include <stdbool.h>

#include "dos64.h"

static void hex(char *out, uint32_t value, int digits)
{
    for(int i = 0; i < digits; i++) out[i] = "0123456789abcdef"[(value >> (4 * (digits - 1 - i))) & 0xF];

    out[digits] = '\0';
}

int main(dos64_pib *pib)
{
    char     number[9];
    int      seen = 0;
    bool     done = false;
    uint64_t last = 0;

    (void)pib;

    if(DOS64_CALL1(DOS64_SYS_KEYBOARD_RAW, DOS64_KEYBOARD_MODE_KEYS) != DOS64_KEYBOARD_MODE_NORMAL ||
       DOS64_CALL1(DOS64_SYS_KEYBOARD_RAW, (uint64_t)-1) != DOS64_KEYBOARD_MODE_KEYS)
    {
        test_write(DOS64_STDAUX, "KEYS: the mode was not taken\r\n");
        return 255;
    }

    // Nothing waits, and asking without waiting says so at once.
    dos64_key_event events[16];

    if(DOS64_CALL3(DOS64_SYS_KEYBOARD_KEYS, events, 16, 0) != 0)
        test_write(DOS64_STDAUX, "KEYS: events before any key\r\n");

    test_write(DOS64_STDAUX, "KEYS: ready\r\n");

    while(!done)
    {
        int64_t count = DOS64_CALL3(DOS64_SYS_KEYBOARD_KEYS, events, 16, 500);

        for(int64_t i = 0; i < count; i++)
        {
            const dos64_key_event *e = &events[i];

            test_write(DOS64_STDAUX, "KEYS: key ");
            hex(number, e->key, 2);
            test_write(DOS64_STDAUX, number);
            test_write(DOS64_STDAUX, e->flags & DOS64_KEY_EVENT_CHARACTER  ? " more"
                                     : e->flags & DOS64_KEY_EVENT_RELEASED ? " up"
                                     : e->flags & DOS64_KEY_EVENT_REPEAT   ? " repeat"
                                                                           : " down");
            test_write(DOS64_STDAUX, " word ");
            hex(number, e->word, 4);
            test_write(DOS64_STDAUX, number);
            test_write(DOS64_STDAUX, " shifts ");
            hex(number, e->shifts, 4);
            test_write(DOS64_STDAUX, number);

            if(e->time < last) test_write(DOS64_STDAUX, " TIME WENT BACK");

            last = e->time;
            test_write(DOS64_STDAUX, "\r\n");
            seen++;

            if(e->key == 0x01 && (e->flags & DOS64_KEY_EVENT_RELEASED)) done = true;
        }
    }

    DOS64_CALL1(DOS64_SYS_KEYBOARD_RAW, DOS64_KEYBOARD_MODE_NORMAL);
    test_write(DOS64_STDAUX, "KEYS: done\r\n");

    return seen;
}