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
 * @file clibtest.c
 * @brief CLIBTEST.EXE: what the DOS64 C Library Reference says of the C library on DOS64.
 *
 * Checks the behaviour the book describes where ISO C lets the system choose, and LLVM libc's that DOS64 patches:
 * getenv() without regard to case, strcoll_l() in strcoll()'s order, text streams' CR LF, rename() over a file, UTF-8
 * conversions, the "C" locale, errno's messages and printf()'s conversions. Ends with how many checks failed.
 */

#include <errno.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

#include <dos64/stdio.h>
#include <dos64/stdlib.h>

static int failures;

static void check(const char *what, int ok)
{
    printf("%-48s %s\n", what, ok ? "ok" : "FAILED");

    if(!ok) failures++;
}

/** Reads FILE's bytes as they are, into @p data; their number. */
static size_t bytes_of(const char *path, char *data, size_t size)
{
    FILE  *file = fopen(path, "rb");
    size_t got  = file ? fread(data, 1, size, file) : 0;

    if(file) fclose(file);

    return got;
}

int main(void)
{
    char        data[64], line[64];
    FILE       *file;
    size_t      got;
    locale_t    c_locale = newlocale(LC_ALL_MASK, "C", (locale_t)0);
    mbstate_t   state    = {0};
    wchar_t     wide;
    const char *path = getenv("PATH");

    check("getenv: PATH is there", path != NULL);
    check("getenv: Path is PATH", path && getenv("Path") == path);
    check("dos64_setenv, then getenv in any case",
          dos64_setenv("ClibTest", "Yes") == 0 && getenv("CLIBTEST") && !strcmp(getenv("clibtest"), "Yes"));
    check("dos64_setenv: NULL removes it", dos64_setenv("CLIBTEST", NULL) == 0 && !getenv("ClibTest"));

    check("strcoll: bytes past 127 come after ASCII", strcoll("\xC3\xB1", "z") > 0);
    check("strcoll_l: in strcoll's order", c_locale && strcoll_l("\xC3\xB1", "z", c_locale) > 0);
    check("setlocale: \"\" is \"C\"", !strcmp(setlocale(LC_ALL, ""), "C"));
    check("setlocale: others are refused", setlocale(LC_ALL, "es_ES") == NULL);

    file = fopen("CLIBTEST.TXT", "w");
    check("fopen \"w\"", file != NULL);
    fputs("one\ntwo\n", file);
    fclose(file);
    got = bytes_of("CLIBTEST.TXT", data, sizeof(data));
    check("text stream: LF is written as CR LF", got == 10 && !memcmp(data, "one\r\ntwo\r\n", 10));

    file = fopen("CLIBTEST.TXT", "r");
    check("text stream: CR LF is read as LF", file && fgets(line, sizeof(line), file) && !strcmp(line, "one\n"));
    if(file) fclose(file);

    file = fopen("CLIBTEST.TXT", "wb");
    fputs("one\n", file);
    fclose(file);
    check("binary stream: LF stays LF", bytes_of("CLIBTEST.TXT", data, sizeof(data)) == 4);

    check("fopen \"wx\" refuses a file that exists", !fopen("CLIBTEST.TXT", "wx") && errno == EEXIST);

    file = fopen("CLIBTEST.NEW", "w");
    fputs("new", file);
    fclose(file);
    check("rename replaces the file of the new name", rename("CLIBTEST.NEW", "CLIBTEST.TXT") == 0);
    got = bytes_of("CLIBTEST.TXT", data, sizeof(data));
    check("rename: the new name has the old file", got == 3 && !memcmp(data, "new", 3));
    check("remove", remove("CLIBTEST.TXT") == 0 && !fopen("CLIBTEST.TXT", "r"));
    check("remove: errno ENOENT for a file that is not there", remove("CLIBTEST.TXT") == -1 && errno == ENOENT);

    check("mbrtowc: UTF-8", mbrtowc(&wide, "\xC3\xB1", 2, &state) == 2 && wide == 0xF1);
    check("strerror: Linux's messages", !strcmp(strerror(ENOENT), "No such file or directory"));

    snprintf(data, sizeof(data), "%b %#x %p %s", 5u, 255u, (void *)0, (char *)0);
    check("printf: %b, %#x, NULL %p and %s", !strcmp(data, "101 0xff (nullptr) (null)"));

    check("dos64_fileno: stdout is handle 1", dos64_fileno(stdout) == 1);
    check("dos64_set_binary: stdout was text", dos64_set_binary(stdout, 1) == 0 && dos64_set_binary(stdout, 0) == 1);
    check("CLOCKS_PER_SEC is 1000", CLOCKS_PER_SEC == 1000);
    check("time is after 2025", time(NULL) > 1735689600);

    printf("CLIBTEST: %d failed\n", failures);
    return failures != 0;
}