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
 * @file aliases.c
 * @brief Checks that what a program was given by 8.3 aliases keeps working after the code page changes.
 *
 * ALIASES <file> <country> <code page>: opens the file, which may be named by aliases, reads its first five bytes,
 * makes the country and the code page the active ones, reads the rest through the same handle, and opens its own
 * program again by the path its PIB gives, which DOS64 keeps by the long names (D392); then puts the country and the
 * code page back. The bytes read go to
 * standard output; "ALIASES.EXE: all passed" or "ALIASES.EXE: failed <bits>" to AUX. NLSFUNC must be loaded, and the
 * country must have the code page.
 */

#include "dos64.h"

int main(dos64_pib *pib)
{
    char        name[260], buffer[128];
    const char *p       = pib->command_line;
    size_t      n       = 0;
    int         country = 0, page = 0, failed = 0;

    while(*p == ' ') p++;

    while(*p && *p != ' ' && n + 1 < sizeof(name)) name[n++] = *p++;

    name[n] = '\0';

    while(*p == ' ') p++;

    while(*p >= '0' && *p <= '9') country = country * 10 + (*p++ - '0');

    while(*p == ' ') p++;

    while(*p >= '0' && *p <= '9') page = page * 10 + (*p++ - '0');

    if(!n || !country || !page)
    {
        test_write(DOS64_STDOUT, "Usage: ALIASES file country codepage\r\n");
        return 1;
    }

    dos64_country_info info;
    int64_t            before = DOS64_CALL0(DOS64_SYS_NLS_GET_CODEPAGE);

    if(DOS64_CALL3(DOS64_SYS_NLS_COUNTRY_INFO, 0, 0, &info) < 0) info.country = 0;
    int64_t file = DOS64_CALL3(DOS64_SYS_OPEN, name, DOS64_OPEN_READ, 0);

    if(file < 0) return test_report("ALIASES.EXE", 1);

    // The first bytes, then the rest in the other code page, through the handle opened by the aliases.
    int64_t first = DOS64_CALL3(DOS64_SYS_READ, file, buffer, 5);

    if(first != 5) failed |= 2;

    if(DOS64_CALL1(DOS64_SYS_NLS_SET_COUNTRY, country) < 0 || DOS64_CALL2(DOS64_SYS_NLS_SET_CODEPAGE, page, 0) < 0)
        failed |= 4;

    int64_t rest = DOS64_CALL3(DOS64_SYS_READ, file, buffer + 5, sizeof(buffer) - 6);

    if(rest <= 0) failed |= 8;

    buffer[5 + (rest > 0 ? rest : 0)] = '\0';
    DOS64_CALL1(DOS64_SYS_CLOSE, file);
    test_write(DOS64_STDOUT, "Read: ");
    test_write(DOS64_STDOUT, buffer);

    // The program's own path names it still.
    int64_t self = DOS64_CALL3(DOS64_SYS_OPEN, pib->program, DOS64_OPEN_READ, 0);

    if(self < 0)
        failed |= 16;
    else
        DOS64_CALL1(DOS64_SYS_CLOSE, self);

    if(info.country) DOS64_CALL1(DOS64_SYS_NLS_SET_COUNTRY, info.country);
    if(before > 0) DOS64_CALL2(DOS64_SYS_NLS_SET_CODEPAGE, before, 0);

    test_write(DOS64_STDOUT, failed ? "ALIASES.EXE: failed\r\n" : "ALIASES.EXE: all passed\r\n");
    return test_report("ALIASES.EXE", failed);
}