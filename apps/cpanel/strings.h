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

        CP_STR_TITLE               = 1,
        CP_STR_NOT_THERE_YET       = 2,
        CP_STR_NO_HELP             = 3,
        CP_STR_APPLY_FAILED        = 4,
        CP_STR_DIALOG_TOO_LARGE    = 5,
        CP_STR_BTN_OK              = 6,
        CP_STR_BTN_CANCEL          = 7,
        CP_STR_BTN_HELP            = 8,
        CP_STR_CATEGORY_REGIONAL   = 9,
        CP_STR_CATEGORY_TIME       = 10,
        CP_STR_CATEGORY_SCREEN     = 11,
        CP_STR_CATEGORY_SYSTEM     = 12,
        CP_STR_CATEGORY_LOADER     = 13,
        CP_STR_CATEGORY_HARDWARE   = 14,
        CP_STR_CATEGORY_NETWORK    = 15,
        CP_STR_CATEGORY_SERIAL     = 16,
        CP_STR_CATEGORY_DISKS      = 17,
        CP_STR_CATEGORY_VDM        = 18,
        CP_STR_CATEGORY_COMMAND    = 19,
        CP_STR_CATEGORY_STARTUP    = 20,
        CP_STR_CATEGORY_THEME      = 21,
        CP_STR_CATEGORY_DISPLAY    = 22,
        CP_STR_TAB_PRESET          = 23,
        CP_STR_TAB_TEXT            = 24,
        CP_STR_TAB_PARTS           = 25,
        CP_STR_TAB_LINES           = 26,
        CP_STR_THEME_PRESET_LINE1  = 27,
        CP_STR_THEME_PRESET_LINE2  = 28,
        CP_STR_THEME_COLOURS_LINE1 = 29,
        CP_STR_THEME_COLOURS_LINE2 = 30,
        CP_STR_THEME_INVALID       = 31,
        CP_STR_THEME_HELP          = 32,
        CP_STR_PRESET_DEFAULT      = 33,
        CP_STR_PRESET_FREEGEM      = 34,
        CP_STR_PRESET_MONOCHROME   = 35,
        CP_STR_PRESET_COLOR        = 36,
        CP_STR_PRESET_LCD_PLASMA   = 37,
        CP_STR_PRESET_BRIGHT       = 38,
        CP_STR_PRESET_PASTEL       = 39,
        CP_STR_PRESET_PASTURE      = 40,
        CP_STR_PRESET_TRAD         = 41,
        CP_STR_PRESET_SUNSET       = 42,
        CP_STR_COLOUR_TEXT         = 43,
        CP_STR_COLOUR_PAPER        = 44,
        CP_STR_COLOUR_MNEMONIC     = 45,
        CP_STR_COLOUR_HIGHLIGHT    = 46,
        CP_STR_COLOUR_SHADOW       = 47,
        CP_STR_COLOUR_DESKTOP_FG   = 48,
        CP_STR_COLOUR_DESKTOP_BG   = 49,
        CP_STR_COLOUR_FACE_FG      = 50,
        CP_STR_COLOUR_FACE_BG      = 51,
        CP_STR_COLOUR_TITLE_FG     = 52,
        CP_STR_COLOUR_TITLE_BG     = 53,
        CP_STR_COLOUR_INACTIVE_FG  = 54,
        CP_STR_COLOUR_INACTIVE_BG  = 55,
        CP_STR_COLOUR_INFO_FG      = 56,
        CP_STR_COLOUR_INFO_BG      = 57,
        CP_STR_COLOUR_TRACK_FG     = 58,
        CP_STR_COLOUR_TRACK_BG     = 59,
        CP_STR_THEME_SAVE_FAILED    = 60,
        CP_STR_DISPLAY_SCALE_LINE1  = 61,
        CP_STR_DISPLAY_SCALE_LINE2  = 62,
        CP_STR_DISPLAY_SCALE_LINE3  = 63,
        CP_STR_DISPLAY_SCALE_LABEL  = 64,
        CP_STR_DISPLAY_SCALE_AUTO   = 65,
        CP_STR_DISPLAY_SCALE_1      = 66,
        CP_STR_DISPLAY_SCALE_2      = 67,
        CP_STR_DISPLAY_SCALE_3      = 68,
        CP_STR_DISPLAY_SCALE_4      = 69,
        CP_STR_DISPLAY_SCALE_CUSTOM = 70,
        CP_STR_DISPLAY_HELP                   = 71,
        CP_STR_DISPLAY_SAVE_FAILED            = 72,
        CP_STR_TAB_SCALE                      = 73,
        CP_STR_TAB_RESOLUTION                 = 74,
        CP_STR_DISPLAY_RESOLUTION_LINE1       = 75,
        CP_STR_DISPLAY_RESOLUTION_LINE2       = 76,
        CP_STR_DISPLAY_RESOLUTION_LINE3       = 77,
        CP_STR_DISPLAY_RESOLUTION_REBOOT      = 78,
        CP_STR_DISPLAY_RESOLUTION_NOW         = 79,
        CP_STR_DISPLAY_RESOLUTION_UNKNOWN     = 80,
        CP_STR_DISPLAY_RESOLUTION_LABEL       = 81,
        CP_STR_DISPLAY_RESOLUTION_KEEP        = 82,
        CP_STR_DISPLAY_RESOLUTION_SAVE_FAILED = 83,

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