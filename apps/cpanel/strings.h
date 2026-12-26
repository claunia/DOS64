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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file strings.h
 * @brief CPANEL's string resources: the texts of cpanel.srs's STRINGTABLE 1, by name (D409).
 *
 * Every user-visible text in the program lives in the string table instead of the code. cp_strings_load()
 * points each id at its text inside the program's mapped image, so the pointers stay valid for the program's
 * lifetime. Each entry's trailing comment in the script names its constant here, and the host test
 * cpanel_strings_tests checks the two never drift apart.
 */

#ifndef CPANEL_STRINGS_H
#define CPANEL_STRINGS_H

#include <sapphire/sapphire.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** The string ids of cpanel.srs's STRINGTABLE 1, in the order the script gives them. */
    enum
    {
        CP_STR_NONE = 0, /**< No string; cp_strings[0] is NULL. */

        CP_STR_TITLE             = 1,
        CP_STR_NOT_THERE_YET     = 2,
        CP_STR_NO_HELP           = 3,
        CP_STR_APPLY_FAILED      = 4,
        CP_STR_DIALOG_TOO_LARGE  = 5,
        CP_STR_BTN_OK            = 6,
        CP_STR_BTN_CANCEL        = 7,
        CP_STR_BTN_HELP          = 8,
        CP_STR_CATEGORY_REGIONAL = 9,
        CP_STR_CATEGORY_TIME     = 10,
        CP_STR_CATEGORY_SCREEN   = 11,
        CP_STR_CATEGORY_SYSTEM   = 12,
        CP_STR_CATEGORY_LOADER   = 13,
        CP_STR_CATEGORY_HARDWARE = 14,
        CP_STR_CATEGORY_NETWORK  = 15,
        CP_STR_CATEGORY_SERIAL   = 16,
        CP_STR_CATEGORY_DISKS    = 17,
        CP_STR_CATEGORY_VDM      = 18,
        CP_STR_CATEGORY_COMMAND  = 19,
        CP_STR_CATEGORY_STARTUP  = 20,
        CP_STR_CATEGORY_THEME    = 21,
        CP_STR_CATEGORY_DISPLAY  = 22,

        CP_STR_COUNT /**< The number of slots of cp_strings. */
    };

    /** The loaded strings, indexed by their id; slot 0 is NULL. */
    extern const char *cp_strings[CP_STR_COUNT];

/** The text of the string with id @p id, loaded from STRINGTABLE 1. */
#define CP_STR(id) (cp_strings[id])

    /** Points each id at its text of the program's STRINGTABLE 1 resource; call once at start-up. */
    void cp_strings_load(sap_handle *h);

#ifdef __cplusplus
}
#endif

#endif