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
 * @file cfginfo.c
 * @brief Checks what CONFIG.SYS set, against tests/lemu/m8-config/CONFIG.SYS; the failure mask goes to AUX.
 *
 * Without that CONFIG.SYS on the boot drive, it fails.
 */

#include "dos64.h"

static int same(const char *a, const char *b) { return a && b && !test_strcmp(a, b); }

int main(dos64_pib *pib)
{
    int               failed = 0;
    dos64_config_info info;

    info.size = sizeof(info);

    if(DOS64_CALL1(DOS64_SYS_CONFIG_INFO, &info) != 0 || info.size != sizeof(info)) failed |= 1 << 0;
    // BUFFERS only makes the cache larger: DOS64's own size, a 128th of the memory, is more with 512 MB.
    if(info.files != 300 || info.buffers < 400) failed |= 1 << 1;
    if(info.last_drive != 13 || DOS64_CALL1(DOS64_SYS_SET_DRIVE, 2) != 13) failed |= 1 << 2;
    if(!info.break_on || DOS64_CALL1(DOS64_SYS_BREAK, -1) != 1) failed |= 1 << 3;
    if(info.country != 34 || info.code_page != 850 || !same(info.country_file, "C:\\DOS64\\COUNTRY.SYS"))
        failed |= 1 << 4;
    if(info.numlock != 1) failed |= 1 << 5;
    if(info.switches != (DOS64_SWITCH_F | DOS64_SWITCH_K)) failed |= 1 << 6;

    // SET: a new variable, one replaced with its name in upper case, and one removed.
    if(!same(test_getenv(pib, "TESTVAR"), "Hello there")) failed |= 1 << 7;
    if(!same(test_getenv(pib, "PATH"), "C:\\DOS64;C:\\TESTS")) failed |= 1 << 8;
    if(test_getenv(pib, "PROMPT") || !test_getenv(pib, "COMSPEC")) failed |= 1 << 9;

    return test_report("CFGINFO.EXE", failed);
}