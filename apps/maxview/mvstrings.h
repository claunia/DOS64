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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file mvstrings.h
 * @brief MAXVIEW's string resources: the texts of maxview.srs's STRINGTABLE 1, by name (D344).
 *
 * The alert texts and button labels live in maxview.srs's STRINGTABLE 1 instead of the code. They are
 * loaded once at start-up with mv_strings_load(), which points each id at its text inside the program's
 * mapped image, so the pointers stay valid for the program's lifetime. An id the resource does not have
 * reads as a "string resource is missing or corrupt" text, so the alerts stay readable even then. Each
 * entry's trailing comment in the script names its constant here, and the host test maxview_menu_tests
 * checks the two never drift apart.
 */

#ifndef MAXVIEW_STRINGS_H
#define MAXVIEW_STRINGS_H

#include <sapphire/sapphire.h>

#ifdef __cplusplus
extern "C"
{
#endif

/** The string ids of maxview.srs's STRINGTABLE 1, in the order the script gives them. */
enum
{
    MV_STR_NONE = 0, /**< No string; mv_strings[0] is NULL. */

    MV_STR_CORRUPT_DIALOG = 1,
    MV_STR_CORRUPT_MENU = 2,
    MV_STR_CANNOT_SAVE_PREFS = 3,
    MV_STR_NOT_THERE_YET = 4,
    MV_STR_CANNOT_RUN_FMT = 5,
    MV_STR_CONFIGURE_SELECT_APP = 6,
    MV_STR_CONFIGURE_NO_APP = 7,
    MV_STR_CONFIGURE_TOO_MANY = 8,
    MV_STR_CANNOT_COPY_FMT = 9,
    MV_STR_COPY_INTO_ITSELF = 10,
    MV_STR_COPY_OPEN_OTHER = 11,
    MV_STR_READONLY_FMT = 12,
    MV_STR_RENAME_CONFLICT = 13,
    MV_STR_NO_FILE_MATCHES = 14,
    MV_STR_CANNOT_FIND_FMT = 15,
    MV_STR_FORMAT_SELECT_DRIVE = 16,
    MV_STR_PASSWORD_RULES = 17,
    MV_STR_PASSWORD_CANNOT_CHANGE = 18,
    MV_STR_SCHEMES_HELP = 19,
    MV_STR_FOLDER_CANNOT_MAKE = 20,
    MV_STR_BTN_OK = 21,
    MV_STR_BTN_CANCEL_EXIT = 22,
    MV_STR_BTN_STOP_GO_ON = 23,

    MV_STR_COUNT /**< The number of slots of mv_strings. */
};

/** The loaded strings, indexed by their id; slot 0 is NULL. */
extern const char *mv_strings[MV_STR_COUNT];

/** The text of the string with id @p id, loaded from STRINGTABLE 1. */
#define MV_STR(id) (mv_strings[id])

/** Points each id at its text of the program's STRINGTABLE 1 resource; call once at start-up. */
void mv_strings_load(sap_handle *h);

#ifdef __cplusplus
}
#endif

#endif
