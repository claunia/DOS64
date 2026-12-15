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
 * @file query.c
 * @brief Asks the TSR left by TSR.EXE how many timer ticks it counted; the failure mask goes to AUX.
 */

#include "dos64.h"

int main(dos64_pib *pib)
{
    int failed = 0;

    (void)pib;

    int64_t before = DOS64_CALL3(DOS64_SYS_SERVICE_CALL, "TSRTEST", 1, 0);

    DOS64_CALL1(DOS64_SYS_SLEEP, 1000);

    int64_t after = DOS64_CALL3(DOS64_SYS_SERVICE_CALL, "tsrtest", 1, 0);

    // 18.2 ticks a second.
    if(before < 0 || after - before < 15 || after - before > 22) failed |= 1 << 0;
    if(DOS64_CALL3(DOS64_SYS_SERVICE_CALL, "TSRTEST", 2, 0) != 42) failed |= 1 << 1;
    if(DOS64_CALL3(DOS64_SYS_SERVICE_CALL, "NOSUCH", 1, 0) != -DOS64_E_FILE_NOT_FOUND) failed |= 1 << 2;
    if(DOS64_CALL3(DOS64_SYS_SERVICE_ADD, "TSRTEST", 0x1000, 0) != -DOS64_E_FILE_EXISTS) failed |= 1 << 3;

    return test_report("QUERY.EXE", failed);
}