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
 * @file cfgmenu.c
 * @brief Stands in for the shell in the M8 menu tests: reports the menu item chosen, %CONFIG%, and what its block set,
 * on AUX.
 *
 * tests/lemu/m8-config/MENU.SYS makes it the SHELL; each item of its menu sets ITEM.
 */

#include "dos64.h"

int main(dos64_pib *pib)
{
    const char *config = test_getenv(pib, "CONFIG");
    const char *item   = test_getenv(pib, "ITEM");
    const char *common = test_getenv(pib, "COMMON");

    test_write(DOS64_STDAUX, "CFGMENU.EXE: CONFIG=");
    test_write(DOS64_STDAUX, config ? config : "(none)");
    test_write(DOS64_STDAUX, " ITEM=");
    test_write(DOS64_STDAUX, item ? item : "(none)");
    test_write(DOS64_STDAUX, " COMMON=");
    test_write(DOS64_STDAUX, common ? common : "(none)");
    test_write(DOS64_STDAUX, "\r\n");

    return 0;
}