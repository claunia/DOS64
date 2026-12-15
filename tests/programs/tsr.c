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
 * @file tsr.c
 * @brief A TSR: counts timer ticks and keys, swallows q, and answers the TSRTEST service after it ends.
 *
 * Service functions: 1 gives the ticks counted, 2 gives 42, 3 gives the keys seen.
 */

#include "dos64.h"

static volatile uint64_t ticks, keys;

static uint64_t timer_hook(void *context, uint64_t tick)
{
    (void)context;
    (void)tick;
    ticks++;

    return 0;
}

static uint64_t keyboard_hook(void *context, uint64_t word)
{
    (void)context;
    keys++;

    return (word & 0xFF) == 'q';
}

static int64_t service(void *context, uint64_t function, uint64_t argument)
{
    (void)context;
    (void)argument;

    switch(function)
    {
        case 1:
            return (int64_t)ticks;
        case 2:
            return 42;
        case 3:
            return (int64_t)keys;
        default:
            return -1;
    }
}

int main(dos64_pib *pib)
{
    (void)pib;

    if(DOS64_CALL3(DOS64_SYS_HOOK, DOS64_HOOK_TIMER, timer_hook, 0) <= 0 ||
       DOS64_CALL3(DOS64_SYS_HOOK, DOS64_HOOK_KEYBOARD, keyboard_hook, 0) <= 0 ||
       DOS64_CALL3(DOS64_SYS_SERVICE_ADD, "TSRTEST", service, 0) != 0)
        return test_report("TSR.EXE", 1);

    test_write(DOS64_STDAUX, "TSR.EXE: staying resident\r\n");
    DOS64_CALL2(DOS64_SYS_KEEP_RESIDENT, 0, 0);

    return test_report("TSR.EXE", 2);  // Never reached.
}