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
 * @brief WRITE.APP's string resources: the texts of write.srs's STRINGTABLE 1, by name.
 *
 * Every user-visible text in the program lives in the string table instead of the code. wt_strings_load()
 * points each id at its text inside the program's mapped image, so the pointers stay valid for the
 * program's lifetime. Each entry's trailing comment in the script names its constant here.
 */

#ifndef WRITE_STRINGS_H
#define WRITE_STRINGS_H

#include <sapphire/sapphire.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** The string ids of STRINGTABLE 1, in the script's order; slot 0 is WT_STR_NONE. */
    enum
    {
        WT_STR_NONE = 0,
        WT_STR_MENU_APP = 1,
        WT_STR_UNTITLED_TITLE = 2,
        WT_STR_MENU_FILE = 3,
        WT_STR_MENU_NEW = 4,
        WT_STR_MENU_OPEN = 5,
        WT_STR_MENU_INSERT_TEXT = 6,
        WT_STR_MENU_INSERT_GRAPHICS = 7,
        WT_STR_MENU_SAVE = 8,
        WT_STR_MENU_SAVE_AS = 9,
        WT_STR_MENU_ABANDON = 10,
        WT_STR_MENU_QUIT = 11,
        WT_STR_MENU_EDIT = 12,
        WT_STR_MENU_INSERT_LINE = 13,
        WT_STR_MENU_CENTER_LINE = 14,
        WT_STR_MENU_DELETE_LINE = 15,
        WT_STR_MENU_MOVE = 16,
        WT_STR_MENU_COPY = 17,
        WT_STR_MENU_DELETE = 18,
        WT_STR_MENU_SEARCH = 19,
        WT_STR_MENU_FIND = 20,
        WT_STR_MENU_REPLACE = 21,
        WT_STR_MENU_FIND_NEXT = 22,
        WT_STR_MENU_REPLACE_NEXT = 23,
        WT_STR_MENU_GOTO = 24,
        WT_STR_MENU_FONT = 25,
        WT_STR_MENU_NORMAL = 26,
        WT_STR_MENU_BOLD = 27,
        WT_STR_MENU_ITALIC = 28,
        WT_STR_MENU_UNDERLINE = 29,
        WT_STR_MENU_PAGE = 30,
        WT_STR_MENU_GRAPHICS_OFF = 31,
        WT_STR_MENU_GRAPHICS_ON = 32,
        WT_STR_MENU_AUTOREFORMAT_ON = 33,
        WT_STR_MENU_AUTOREFORMAT_OFF = 34,
        WT_STR_MENU_INSERT_MODE_ON = 35,
        WT_STR_MENU_INSERT_MODE_OFF = 36,
        WT_STR_MENU_SHOW_RULER = 37,
        WT_STR_MENU_HIDE_RULER = 38,
        WT_STR_MENU_TABS_MARGINS = 39,
        WT_STR_MENU_FORMAT = 40,
        WT_STR_MENU_OPTIONS = 41,
        WT_STR_MENU_SHORTCUTS = 42,
        WT_STR_MENU_PREFERENCES = 43,
        WT_STR_MENU_WRITE_INFO = 44,
        WT_STR_ABOUT = 45,
        WT_STR_STATUS = 46,
        WT_STR_BTN_OK = 47,
        WT_STR_OPEN_TITLE = 48,
        WT_STR_CANNOT_OPEN = 49,
        WT_STR_SYMBOLS_NOTE = 50,
        WT_STR_MENU_SIZE_10 = 51,
        WT_STR_MENU_SIZE_12 = 52,
        WT_STR_MENU_SIZE_14 = 53,
        WT_STR_MENU_SIZE_16 = 54,
        WT_STR_MENU_SIZE_20 = 55,
        WT_STR_MENU_SIZE_24 = 56,
        WT_STR_STATUS_LINE = 57,
        WT_STR_TABS_TITLE = 58,
        WT_STR_TABS_HINT1 = 59,
        WT_STR_TABS_HINT2 = 60,
        WT_STR_BTN_CANCEL = 61,
        WT_STR_BAD_NUMBER = 62,
        WT_STR_SAVE_TITLE = 63,
        WT_STR_CANNOT_SAVE = 64,
        WT_STR_STATUS_PAGE = 65,
        WT_STR_NOT_FOUND = 66,
        WT_STR_PLACE_MOVE = 67,
        WT_STR_PLACE_COPY = 68,
        WT_STR_INSERT_TITLE = 69,
        WT_STR_PIC_NOTE = 70,
        WT_STR_PIC_TITLE = 71,
        WT_STR_INF_SAVE_FAIL = 72,
        WT_STR_ABOUT_CREDITS = 73,
        WT_STR_UNSAVED = 74,
        WT_STR_UNSAVED_QUIT = 75,
        WT_STR_EXISTS = 76,
        WT_STR_BTN_OK_CANCEL = 77,
        WT_STR_MENU_FONT_PICK = 78,
        WT_STR_FONT_NONE = 79,
        WT_STR_COUNT
    };

    /** The loaded strings, indexed by their id; slot 0 is NULL. */
    extern const char *wt_strings[WT_STR_COUNT];

    /** The string of an id, as the menus and the drawing code read it. */
#define WT_STR(id) (wt_strings[(id)])

    /** Loads STRINGTABLE 1 once at start-up. */
    void wt_strings_load(sap_handle *h);

#ifdef __cplusplus
}
#endif

#endif