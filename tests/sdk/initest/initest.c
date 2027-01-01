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
 * @file initest.c
 * @brief Runtime test of the SDK's inih: an INI file as DOS's programs write them, with CR LF, read from disk and from
 * memory, and the line of what is wrong.
 *
 * Prints "initest: ok" when everything matches, else what failed; the exit code is the number of failures.
 */

#include <stdio.h>
#include <string.h>

#include <ini.h>

static int  failures;
static char seen[1024];

static void check(int ok, const char *what)
{
    if(ok) return;

    printf("initest: failed: %s\n", what);
    failures++;
}

static int on_value(void *user, const char *section, const char *name, const char *value)
{
    (void)user;

    size_t length = strlen(seen);

    snprintf(seen + length, sizeof(seen) - length, "[%s]%s=%s;", section, name, value);
    return 1;
}

int main(void)
{
    static const char document[] = "\xEF\xBB\xBF; DOS64\r\nTOP=1\r\n[Disk]\r\n# a comment\r\nPath = C:\\DOS64 \r\n"
                                   "Label=A\xC3\xB1o ; said after\r\nList: a\r\n   b\r\n";
    static const char result[]   = "[]TOP=1;[Disk]Path=C:\\DOS64;[Disk]Label=A\xC3\xB1o;[Disk]List=a;[Disk]List=b;";
    static const char name[]     = "INITEST.INI";

    check(ini_parse_string(document, on_value, NULL) == 0 && !strcmp(seen, result), "a document in memory");

    FILE *file = fopen(name, "wb");
    int   ok   = file && fputs(document, file) >= 0;

    if(file) ok = !fclose(file) && ok;

    seen[0] = 0;
    check(ok && ini_parse(name, on_value, NULL) == 0 && !strcmp(seen, result), "a file");
    remove(name);

    check(ini_parse(name, on_value, NULL) == -1, "a file that is not there");
    check(ini_parse_string("a=1\r\nwrong\r\nb=2\r\n", on_value, NULL) == 2, "the line of an error");

    if(!failures) puts("initest: ok");

    return failures;
}