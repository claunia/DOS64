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
    MV_STR_FOLDER_CANNOT_MAKE = 20,
    MV_STR_BTN_OK = 21,
    MV_STR_BTN_CANCEL_EXIT = 22,
    MV_STR_BTN_STOP_GO_ON = 23,

    MV_STR_DISK_DRIVES_TITLE = 24,
    MV_STR_NEW_FOLDER = 25,
    MV_STR_STATUS_COUNTS_FMT = 26,
    MV_STR_STATUS_SORTED_FMT = 27,
    MV_STR_ORDER_NAME = 28,
    MV_STR_ORDER_TYPE = 29,
    MV_STR_ORDER_SIZE = 30,
    MV_STR_ORDER_DATE = 31,
    MV_STR_DRIVE_DISKETTE = 32,
    MV_STR_DRIVE_HARD_DISK = 33,
    MV_STR_DRIVE_CD_ROM = 34,
    MV_STR_DRIVE_NETWORK = 35,
    MV_STR_DRIVE_RAM_DISK = 36,
    MV_STR_PASSWORD_FOLDER_TITLE = 37,
    MV_STR_PASSWORD_FILE_TITLE = 38,
    MV_STR_WRONG_PASSWORD = 39,
    MV_STR_CONFIRM_COPY_TITLE = 40,
    MV_STR_CONFIRM_DELETE_TITLE = 41,
    MV_STR_CONFIRM_FOLDERS_FMT = 42,
    MV_STR_CONFIRM_FILES_FMT = 43,
    MV_STR_VERB_COPY = 44,
    MV_STR_VERB_DELETE = 45,
    MV_STR_CONFIRM_COPY_HELP = 46,
    MV_STR_CONFIRM_DELETE_HELP = 47,
    MV_STR_DATE_FMT = 48,
    MV_STR_DATE_UNKNOWN = 49,
    MV_STR_TIME_AM = 50,
    MV_STR_TIME_PM = 51,
    MV_STR_MONTH_JAN = 52,
    MV_STR_MONTH_FEB = 53,
    MV_STR_MONTH_MAR = 54,
    MV_STR_MONTH_APR = 55,
    MV_STR_MONTH_MAY = 56,
    MV_STR_MONTH_JUN = 57,
    MV_STR_MONTH_JUL = 58,
    MV_STR_MONTH_AUG = 59,
    MV_STR_MONTH_SEP = 60,
    MV_STR_MONTH_OCT = 61,
    MV_STR_MONTH_NOV = 62,
    MV_STR_MONTH_DEC = 63,
    MV_STR_INFO_SIZE_FMT = 64,
    MV_STR_INFO_MODIFIED_FMT = 65,
    MV_STR_INFO_CREATED_FMT = 66,
    MV_STR_INFO_FOLDERS_FMT = 67,
    MV_STR_INFO_FILES_FMT = 68,
    MV_STR_INFO_BYTES_USED_FMT = 69,
    MV_STR_INFO_DRIVE_ID_FMT = 70,
    MV_STR_INFO_LABEL_FMT = 71,
    MV_STR_INFO_BYTES_FREE_FMT = 72,
    MV_STR_CONFLICT_CURRENT_FMT = 73,
    MV_STR_OPEN_APP_TITLE_FMT = 74,
    MV_STR_OPEN_DOC_TITLE_FMT = 75,
    MV_STR_OPEN_RUN_TITLE = 76,
    MV_STR_VIEW_STATUS_FMT = 77,
    MV_STR_VIEW_HEX_NOTE = 78,
    MV_STR_INFO_VERSION_FMT = 79,
    MV_STR_ICON_ACCOUNTING = 80,
    MV_STR_ICON_COMMUNICATIONS = 81,
    MV_STR_ICON_DATABASE = 82,
    MV_STR_ICON_DRAW = 83,
    MV_STR_ICON_DESKTOP_PUBLISHING = 84,
    MV_STR_ICON_EDUCATION = 85,
    MV_STR_ICON_GAMES = 86,
    MV_STR_ICON_GENERIC = 87,
    MV_STR_ICON_GRAPH = 88,
    MV_STR_ICON_MULTI_FUNCTION = 89,
    MV_STR_ICON_OUTLINE = 90,
    MV_STR_ICON_PAINT = 91,
    MV_STR_ICON_PROGRAMMER_TOOL = 92,
    MV_STR_ICON_PROJECT = 93,
    MV_STR_ICON_SPREADSHEET = 94,
    MV_STR_ICON_WORD_PROCESSOR = 95,
    MV_STR_CONFIGURE_APP_LABEL = 96,
    MV_STR_CONFIGURE_FILES_LABEL = 97,
    MV_STR_CONFIGURE_NAME_FMT = 98,
    MV_STR_TOO_MANY_WINDOWS   = 99,
    MV_STR_COMPUTER           = 100,
    MV_STR_CONTROL_PANEL      = 101,
    MV_STR_GROUP_MAIN         = 102,
    MV_STR_GROUP_ACCESSORIES  = 103,
    MV_STR_SHORTCUT_CALCULATOR = 104,
    MV_STR_SHORTCUT_CLOCK     = 105,
    MV_STR_SELECT_GROUP_WINDOW = 106,
    MV_STR_GROUP_EXISTS_FMT   = 107,
    MV_STR_TOO_MANY_GROUPS    = 108,
    MV_STR_GROUP_FULL         = 109,
    MV_STR_CONFIRM_REMOVE_GROUP_FMT = 110,
    MV_STR_CONFIRM_REMOVE_SHORTCUT_FMT = 111,
    MV_STR_BTN_YES_NO         = 112,
    MV_STR_SHORTCUT_NEEDS_BOTH = 113,
    MV_STR_GROUP_EMPTY        = 114,
    MV_STR_MENU_HIDE_TREE     = 115,
    MV_STR_MENU_SHOW_TREE     = 116,
    MV_STR_PRESS_ANY_KEY      = 117,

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
