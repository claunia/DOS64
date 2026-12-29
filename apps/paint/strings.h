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
 * @brief PAINT.APP's string resources: the texts of paint.srs's STRINGTABLE 1, by name.
 *
 * Every user-visible text in the program lives in the string table instead of the code. pt_strings_load()
 * points each id at its text inside the program's mapped image, so the pointers stay valid for the program's
 * lifetime. Each entry's trailing comment in the script names its constant here, and the host test
 * paint_strings_tests checks the two never drift apart.
 */

#ifndef PAINT_STRINGS_H
#define PAINT_STRINGS_H

#include <sapphire/sapphire.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** The string ids of STRINGTABLE 1, in the script's order; slot 0 is PT_STR_NONE. */
    enum
    {
        PT_STR_NONE = 0,
        PT_STR_MENU_APP           = 1,
        PT_STR_UNTITLED           = 2,
        PT_STR_MENU_FILE          = 3,
        PT_STR_MENU_NEW           = 4,
        PT_STR_MENU_OPEN          = 5,
        PT_STR_MENU_CLOSE         = 6,
        PT_STR_MENU_SAVE          = 7,
        PT_STR_MENU_SAVE_AS       = 8,
        PT_STR_MENU_ABANDON       = 9,
        PT_STR_MENU_TO_OUTPUT     = 10,
        PT_STR_MENU_QUIT          = 11,
        PT_STR_MENU_TOOLS         = 12,
        PT_STR_MENU_UNDO          = 13,
        PT_STR_MENU_GRID_ON       = 14,
        PT_STR_MENU_TRANSPARENT_ON = 15,
        PT_STR_MENU_BRUSH_SHAPE   = 16,
        PT_STR_MENU_VIEW_PICTURE  = 17,
        PT_STR_MENU_SIZE_PICTURE  = 18,
        PT_STR_MENU_SELECTION     = 19,
        PT_STR_MENU_CLEAR         = 20,
        PT_STR_MENU_COMPLEMENT    = 21,
        PT_STR_MENU_FLIP_H        = 22,
        PT_STR_MENU_FLIP_V        = 23,
        PT_STR_MENU_PATTERNS      = 24,
        PT_STR_MENU_HIDE_PATTERNS = 25,
        PT_STR_MENU_MAKE_PATTERN  = 26,
        PT_STR_MENU_EDIT_PATTERN  = 27,
        PT_STR_MENU_LOAD_PATTERNS = 28,
        PT_STR_MENU_SAVE_PATTERNS = 29,
        PT_STR_MENU_TYPEFACE      = 30,
        PT_STR_MENU_SYSTEM        = 31,
        PT_STR_MENU_SWISS         = 32,
        PT_STR_MENU_DUTCH         = 33,
        PT_STR_MENU_7PT           = 34,
        PT_STR_MENU_8PT           = 35,
        PT_STR_MENU_10PT          = 36,
        PT_STR_MENU_14PT          = 37,
        PT_STR_MENU_16PT          = 38,
        PT_STR_MENU_18PT          = 39,
        PT_STR_MENU_20PT          = 40,
        PT_STR_MENU_28PT          = 41,
        PT_STR_MENU_36PT          = 42,
        PT_STR_MENU_72PT          = 43,
        PT_STR_MENU_TYPESTYLE     = 44,
        PT_STR_MENU_NORMAL        = 45,
        PT_STR_MENU_BOLD          = 46,
        PT_STR_MENU_ITALIC        = 47,
        PT_STR_MENU_UNDERLINE     = 48,
        PT_STR_MENU_LEFT_JUSTIFY  = 49,
        PT_STR_MENU_CENTER        = 50,
        PT_STR_MENU_RIGHT_JUSTIFY = 51,
        PT_STR_MENU_PAINT_INFO    = 52,
        PT_STR_MENU_SNAPSHOT      = 53,
        PT_STR_ABOUT              = 54,
        PT_STR_NOT_THERE_YET      = 55,
        PT_STR_BTN_OK             = 56,
        PT_STR_PATTERN_NONE       = 57,
        PT_STR_TOOL_TEXT          = 58,
        PT_STR_OPEN_TITLE         = 59,
        PT_STR_CANNOT_OPEN        = 60,
        PT_STR_CANNOT_SAVE        = 61,
        PT_STR_TOO_MANY           = 62,
        PT_STR_EDIT_PATTERN_TITLE = 63,
        PT_STR_OK                 = 64,
        PT_STR_CANCEL             = 65,
        PT_STR_LOAD_PATTERNS_TITLE = 66,
        PT_STR_SAVE_PATTERNS_TITLE = 67,
        PT_STR_BRUSH_SHAPE_TITLE   = 68,
        PT_STR_VIEW_PICTURE_TITLE  = 69,
        PT_STR_SIZE_PICTURE_TITLE  = 70,
        PT_STR_SIZE_FULL           = 71,
        PT_STR_SIZE_HALF           = 72,
        PT_STR_SIZE_QUARTER        = 73,
        PT_STR_SIZE_SCREEN         = 74,
        PT_STR_MENU_GRID_OFF       = 75,
        PT_STR_MENU_TRANSPARENT_OFF = 76,
        PT_STR_MENU_SHOW_PATTERNS  = 77,
        PT_STR_NEW_BAD_SIZE        = 78,
        PT_STR_NEW_NO_MEMORY       = 79,

        PT_STR_COUNT /**< The number of slots of pt_strings. */
    };

    /** The loaded strings, indexed by their id; slot 0 is NULL. */
    extern const char *pt_strings[PT_STR_COUNT];

    /** The text of the string with id @p id, loaded from STRINGTABLE 1. */
#define PT_STR(id) (pt_strings[id])

    /** Points each id at its text of the program's STRINGTABLE 1 resource; call once at start-up. */
    void pt_strings_load(sap_handle *h);

#ifdef __cplusplus
}
#endif

#endif