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
 * @file nlstest.c
 * @brief NLSTEST.EXE: the national language support functions of <dos64/dos64.h>, DOS64's calls of group 0Fh.
 *
 * Calls each of them, shows what it gave, and checks what can be checked without changing the system for good: the
 * current country against its information, another country's, the code pages, the keyboard, the DBCS tables, the
 * errors of a bad font, a bad layout and a layout not installed, and a change of code page with
 * DOS64_NLS_SELECT_DEVICE, which it undoes. Ends with how many checks failed.
 */

#include <stdio.h>

#include <dos64/dos64.h>

static int failures;

static void check(const char *what, int ok)
{
    printf("%-44s %s\n", what, ok ? "ok" : "FAILED");

    if(!ok) failures++;
}

int main(void)
{
    static dos64_country_info info;
    dos64_keyb_info           keyb;
    uint16_t                  pages[16];
    uint8_t                   table[DOS64_DBCS_TABLE_SIZE];
    static uint8_t            glyphs[256 * 12];
    unsigned                  system = 0;
    int64_t                   active, other = 0, r, n;

    r = dos64_nlsfunc(NULL);
    printf("NLSFUNC installed: %lld\n", (long long)r);
    check("dos64_nlsfunc(NULL) asks", r == 0 || r == 1);

    active = dos64_get_codepage(&system);
    printf("Code page %lld, system code page %u\n", (long long)active, system);
    check("dos64_get_codepage", active > 0 && system > 0);

    r = dos64_get_country(0, 0, &info);
    printf("Country %lld, code page %u, date separator '%c', decimal '%c'\n", (long long)r, info.codepage,
           info.info.date_separator[0], info.info.decimal[0]);
    check("dos64_get_country(0): the current one", r > 0 && r == info.country && info.codepage == active);

    r = dos64_get_country(49, 850, &info);
    check("dos64_get_country(49, 850): Germany", r == 49 && info.codepage == 850 && info.info.decimal[0] == ',');

    n = dos64_get_codepages(pages, 16);
    printf("Code pages of the country:");

    for(int64_t i = 0; i < n && i < 16; i++)
    {
        printf(" %u", pages[i]);

        if(pages[i] != active && !other) other = pages[i];
    }

    printf("\n");
    check("dos64_get_codepages", n > 0);

    n = dos64_get_font_codepages(pages, 16);
    printf("Code pages with fonts:");

    for(int64_t i = 0; i < n && i < 16; i++) printf(" %u", pages[i]);

    printf("\n");
    check("dos64_get_font_codepages", n >= 0);

    r = dos64_keyb_get_info(&keyb);
    printf("Keyboard layout '%s', installed %u, active %u\n", keyb.name, keyb.installed, keyb.active);
    check("dos64_keyb_get_info", r >= 0);

    if(!keyb.installed)
        check("dos64_keyb_select(1) without a layout", dos64_keyb_select(1) == -(int64_t)DOS64_E_INVALID_FUNCTION);

    check("dos64_keyb_select(0)", dos64_keyb_select(keyb.installed ? keyb.active : 0) == 0);
    check("dos64_keyb_install of 4 bytes", dos64_keyb_install(glyphs, 4) == -(int64_t)DOS64_E_INVALID_DATA);

    r = dos64_get_dbcs_table(0, 0, table, sizeof(table));
    check("dos64_get_dbcs_table(0): single-byte", r == 4 && table[2] == 0 && table[3] == 0);

    r = dos64_get_dbcs_table(81, 932, table, sizeof(table));
    printf("DBCS lead bytes of Japan in 932:");

    for(int64_t i = 2; i + 1 < r; i += 2) printf(" %02X-%02X", table[i], table[i + 1]);

    printf("\n");
    check("dos64_get_dbcs_table(81, 932)", r > 4 && table[2] == 0x81);

    check("dos64_prepare_font of 12 rows",
          dos64_prepare_font((unsigned)active, 12, glyphs) == -(int64_t)DOS64_E_INVALID_PARAMETER);
    check("dos64_set_country of the current one", dos64_set_country((unsigned)dos64_get_country(0, 0, &info)) == 0);
    check("dos64_set_codepage of the active one", dos64_set_codepage((unsigned)active, 0) == 0);

    if(other)
    {
        if(dos64_nlsfunc(NULL) == 0)
            check("dos64_set_codepage without NLSFUNC",
                  dos64_set_codepage((unsigned)other, 0) == -(int64_t)DOS64_E_INVALID_FUNCTION);

        r = dos64_set_codepage((unsigned)other, DOS64_NLS_SELECT_DEVICE);
        printf("Selecting code page %lld: %lld\n", (long long)other, (long long)r);

        if(r == 0)
        {
            check("dos64_set_codepage with DOS64_NLS_SELECT_DEVICE", dos64_get_codepage(NULL) == other);
            check("dos64_set_codepage back", dos64_set_codepage((unsigned)active, DOS64_NLS_SELECT_DEVICE) == 0);
        }
    }

    printf("NLSTEST: %d failed\n", failures);
    return failures != 0;
}