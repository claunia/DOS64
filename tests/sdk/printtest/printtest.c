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
 * @file printtest.c
 * @brief PRINTTEST.EXE: checks a network printer's print jobs (D266).
 *
 *     PRINTTEST n
 *
 * LPTn must be a printer share NET USE connected. Checks DOS64_SYS_NET_PRINTER: the setup string and the mode, set and
 * read back, separate and combined jobs, and a flush. It prints three jobs on LPTn, which the server's printer then
 * holds: "<SETUP>one<TAB>two", tab kept in binary mode, ended by the flush; "<SETUP>three", ended as the handle closes;
 * and "four    five" in text mode with no setup string, ended as the program ends with the handle left open. Ends
 * with "PRINTTEST: passed", exit code 0, or "PRINTTEST: FAILED", exit code 1.
 */

#include <stdio.h>
#include <string.h>

#include <dos64/dos64.h>

static int failures;

/** Says what @p what gave, and counts it as a failure unless it is @p expected. */
static void check(const char *what, int64_t result, int64_t expected)
{
    printf("PRINTTEST: %s: %lld%s\n", what, (long long)result, result == expected ? "" : " (wrong)");

    if(result != expected) failures++;
}

int main(int argc, char *argv[])
{
    unsigned n = argc == 2 && argv[1][0] >= '1' && argv[1][0] <= '3' && !argv[1][1] ? (unsigned)(argv[1][0] - '0') : 0;
    char     name[8], setup[DOS64_PRINTER_SETUP_MAX];

    if(!n)
    {
        puts("PRINTTEST n");
        return 2;
    }

    snprintf(name, sizeof(name), "LPT%u", n);

    check("set setup", dos64_net_printer(n, DOS64_PRINTER_SET_SETUP, (uint64_t)"<SETUP>", 7), 0);
    check("get setup", dos64_net_printer(n, DOS64_PRINTER_GET_SETUP, (uint64_t)setup, sizeof(setup)), 7);
    check("setup read back", memcmp(setup, "<SETUP>", 7), 0);
    check("too long a setup", dos64_net_printer(n, DOS64_PRINTER_SET_SETUP, (uint64_t)setup, 65),
          -DOS64_E_INVALID_PARAMETER);
    check("binary", dos64_net_printer(n, DOS64_PRINTER_SET_MODE, DOS64_PRINTER_BINARY, 0), 0);
    check("mode", dos64_net_printer(n, DOS64_PRINTER_GET_MODE, 0, 0), DOS64_PRINTER_BINARY);
    check("jobs", dos64_net_printer(0, DOS64_PRINTER_GET_JOBS, 0, 0), DOS64_PRINTER_SEPARATE);
    check("combined", dos64_net_printer(0, DOS64_PRINTER_SET_JOBS, DOS64_PRINTER_COMBINED, 0), 0);
    check("jobs now", dos64_net_printer(0, DOS64_PRINTER_GET_JOBS, 0, 0), DOS64_PRINTER_COMBINED);
    check("separate", dos64_net_printer(0, DOS64_PRINTER_SET_JOBS, DOS64_PRINTER_SEPARATE, 0), 0);
    check("not a network printer", dos64_net_printer(n % 3 + 1, DOS64_PRINTER_GET_MODE, 0, 0), -DOS64_E_INVALID_DRIVE);

    int64_t handle = dos64_open(name, DOS64_OPEN_WRITE, 0);

    check("open", handle >= 0, 1);
    check("first job", dos64_write(handle, "one\ttwo\r\n", 9), 9);
    check("flush", dos64_net_printer(n, DOS64_PRINTER_FLUSH, 0, 0), 0);
    check("second job", dos64_write(handle, "three\r\n", 7), 7);
    check("close", dos64_close(handle), 0);

    // The third: text mode, no setup string, and the handle left open for the program's end to print it.
    check("text", dos64_net_printer(n, DOS64_PRINTER_SET_MODE, DOS64_PRINTER_TEXT, 0), 0);
    check("no setup", dos64_net_printer(n, DOS64_PRINTER_SET_SETUP, 0, 0), 0);
    handle = dos64_open(name, DOS64_OPEN_WRITE, 0);
    check("third job", dos64_write(handle, "four\tfive\r\n", 11), 11);

    puts(failures ? "PRINTTEST: FAILED" : "PRINTTEST: passed");
    return failures ? 1 : 0;
}