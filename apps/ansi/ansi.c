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
 * @file ansi.c
 * @brief ANSI.SYS: the console takes ANSI escape sequences, colours and cursor moves, as MS-DOS's ANSI.SYS made it.
 *
 * Loaded by DEVICE=ANSI.SYS in CONFIG.SYS, it filters what programs write to CON (D126): lib/ansi reads the escape
 * sequences, which this carries out on the screen through the kernel's dos64k_screen_* functions. Without it, the
 * console drops the sequences. MS-DOS's switches are accepted: /X and /K, which concern the extended keys, which
 * DOS64's keyboard gives as it gives them, and /R, for screen readers.
 */

#include <dos64/driver.h>
#include <dos64/syscalls.h>
#include <drvargs/drvargs.h>

#include <ansi/parser.h>

static ansi_parser parser;
static uint32_t    saved_column, saved_row;

/** Clips a position to 0 .. limit - 1. */
static uint32_t clip(int64_t value, uint32_t limit)
{
    if(value < 0) return 0;

    return value >= (int64_t)limit ? limit - 1 : (uint32_t)value;
}

/** Blanks from (column, row) to (last_column, last_row), the start and end in the same or later rows. */
static void erase(uint32_t column, uint32_t row, uint32_t last_column, uint32_t last_row, uint32_t columns)
{
    uint8_t attribute = dos64k_screen_attribute();

    if(row == last_row)
    {
        dos64k_screen_scroll(column, row, last_column, row, 0, attribute);
        return;
    }

    dos64k_screen_scroll(column, row, columns - 1, row, 0, attribute);

    if(last_row > row + 1) dos64k_screen_scroll(0, row + 1, columns - 1, last_row - 1, 0, attribute);

    dos64k_screen_scroll(0, last_row, last_column, last_row, 0, attribute);
}

/** The keys of the cursor position report, ESC[row;columnR, counted from 1. */
static void report(uint32_t column, uint32_t row)
{
    char     text[24];
    uint32_t length = 0;

    text[length++] = 0x1B;
    text[length++] = '[';

    for(int part = 0; part < 2; part++)
    {
        uint32_t value = (part ? column : row) + 1;
        char     digits[10];
        int      count = 0;

        do digits[count++] = (char)('0' + value % 10);
        while(value /= 10);

        while(count) text[length++] = digits[--count];

        text[length++] = part ? 'R' : ';';
    }

    for(uint32_t i = 0; i < length; i++) dos64k_keyboard_stuff((uint8_t)text[i]);
}

/** Carries out @p action; the bytes to show go to @p shown, and how many they are is returned. */
static size_t act(const ansi_action *action, uint8_t *shown)
{
    uint32_t columns, rows, column, row;

    if(action->kind == ANSI_SHOW)
    {
        shown[0] = (uint8_t)action->a;
        return 1;
    }

    if(action->kind == ANSI_NONE) return 0;

    dos64k_screen_size(&columns, &rows);
    dos64k_screen_cursor(&column, &row);

    switch(action->kind)
    {
        case ANSI_ATTRIBUTE:
            dos64k_screen_set_attribute((uint8_t)action->a);
            break;
        case ANSI_CURSOR_TO:
            dos64k_screen_set_cursor(clip(action->a, columns), clip(action->b, rows));
            break;
        case ANSI_CURSOR_BY:
            dos64k_screen_set_cursor(clip((int64_t)column + action->a, columns), clip((int64_t)row + action->b, rows));
            break;
        case ANSI_SAVE_CURSOR:
            saved_column = column;
            saved_row    = row;
            break;
        case ANSI_RESTORE_CURSOR:
            dos64k_screen_set_cursor(clip(saved_column, columns), clip(saved_row, rows));
            break;
        case ANSI_ERASE_DISPLAY:
            if(action->a == 0)
                erase(column, row, columns - 1, rows - 1, columns);
            else if(action->a == 1)
                erase(0, 0, column, row, columns);
            else
            {
                // As ANSI.SYS: the whole screen, and the cursor goes home.
                dos64k_screen_scroll(0, 0, columns - 1, rows - 1, 0, dos64k_screen_attribute());
                dos64k_screen_set_cursor(0, 0);
            }
            break;
        case ANSI_ERASE_LINE:
            if(action->a == 0)
                erase(column, row, columns - 1, row, columns);
            else if(action->a == 1)
                erase(0, row, column, row, columns);
            else
                erase(0, row, columns - 1, row, columns);
            break;
        case ANSI_REPORT_CURSOR:
            report(column, row);
            break;
        default:
            break;  // Modes: the screen's are MODE's, and lines always wrap.
    }

    return 0;
}

/** The console's filter: each byte written to CON. */
static size_t filter(uint8_t byte, uint8_t shown[3])
{
    ansi_action action;
    bool        pending = ansi_feed(&parser, byte, dos64k_screen_attribute(), &action);
    size_t      count   = act(&action, shown);

    if(pending)
    {
        ansi_pending(&parser, &action);
        count += act(&action, shown + count);
    }

    return count;
}

/** True when the command line has /Q. */
/**
 * Reads the command line into @p quiet: /Q, and MS-DOS's /X, /K and /R, accepted and ignored. False for anything else,
 * about which the driver says nothing, as the kernel tells the user (D279).
 */
static bool read_switches(const char *arguments, bool *quiet)
{
    const drvargs_switch switches[] = {
        { "Q", quiet},
        { "X",  NULL},
        { "K",  NULL},
        { "R",  NULL},
        {NULL,  NULL}
    };

    return drvargs_switches(arguments, switches);
}

int DriverEntry(const dos64_driver_info *info)
{
    if(info->abi < 5)
    {
        dos64k_log("ANSI.SYS needs a newer DOS64");
        return -DOS64_E_INVALID_FUNCTION;
    }

    bool quiet = false;

    if(!read_switches(info->arguments, &quiet)) return -DOS64_E_INVALID_PARAMETER;

    ansi_init(&parser);
    dos64k_set_console_filter(filter);

    // The announcement, which /Q leaves out (D135).
    if(!quiet)
        dos64k_print("ANSI.SYS: ANSI escape sequences on the console");
    else
        dos64k_log("ANSI.SYS: ANSI escape sequences on the console");

    return 0;
}