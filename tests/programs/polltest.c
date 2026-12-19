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
 * @file polltest.c
 * @brief Checks POWER's settings (D205): with ADV:MAX a program that polls the keyboard for two seconds leaves the
 * processor mostly idle, and with STD it keeps it busy. The failure mask goes to AUX.
 */

#include "dos64.h"

/** The share of two seconds of polling the keyboard that the processor was idle, in percent. */
static uint64_t idle_while_polling(void)
{
    dos64_power_status before = {.size = sizeof(before)}, after = {.size = sizeof(after)};

    DOS64_CALL1(DOS64_SYS_POWER_STATUS, &before);

    int64_t start = DOS64_CALL0(DOS64_SYS_TICKS);

    // Only status calls: TICKS every so often would itself count as polling.
    for(uint64_t n = 0;; n++)
    {
        DOS64_CALL0(DOS64_SYS_CONSOLE_STATUS);

        if(!(n & 1023) && DOS64_CALL0(DOS64_SYS_TICKS) - start >= 2000) break;
    }

    DOS64_CALL1(DOS64_SYS_POWER_STATUS, &after);

    uint64_t up = after.up_us - before.up_us;

    return up ? (after.idle_us - before.idle_us) * 100 / up : 0;
}

int main(dos64_pib *pib)
{
    int     failed = 0;
    int64_t old    = DOS64_CALL1(DOS64_SYS_POWER_SETTING, (uint64_t)-1);

    (void)pib;

    if(old != DOS64_POWER_ADV_REG) failed |= 1 << 0;

    DOS64_CALL1(DOS64_SYS_POWER_SETTING, DOS64_POWER_ADV_MAX);

    if(idle_while_polling() < 50) failed |= 1 << 1;

    DOS64_CALL1(DOS64_SYS_POWER_SETTING, DOS64_POWER_STD);

    if(idle_while_polling() > 20) failed |= 1 << 2;

    if(DOS64_CALL1(DOS64_SYS_POWER_SETTING, 9) >= 0) failed |= 1 << 3;

    DOS64_CALL1(DOS64_SYS_POWER_SETTING, (uint64_t)old);

    return test_report("POLLTEST", failed);
}