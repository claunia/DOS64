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
        CP_STR_TAB_COUNTRY                    = 84,
        CP_STR_TAB_CODEPAGE                   = 85,
        CP_STR_TAB_KEYBOARD                   = 86,
        CP_STR_REGIONAL_COUNTRY_LINE1         = 87,
        CP_STR_REGIONAL_COUNTRY_LINE2         = 88,
        CP_STR_REGIONAL_COUNTRY_LINE3         = 89,
        CP_STR_REGIONAL_COUNTRY_LABEL         = 90,
        CP_STR_REGIONAL_CODEPAGE_LINE1        = 91,
        CP_STR_REGIONAL_CODEPAGE_LINE2        = 92,
        CP_STR_REGIONAL_CODEPAGE_LINE3        = 93,
        CP_STR_REGIONAL_CODEPAGE_LABEL        = 94,
        CP_STR_REGIONAL_KEYBOARD_LINE1        = 95,
        CP_STR_REGIONAL_KEYBOARD_LINE2        = 96,
        CP_STR_REGIONAL_KEYBOARD_LINE3        = 97,
        CP_STR_REGIONAL_KEYBOARD_LABEL        = 98,
        CP_STR_REGIONAL_HELP                  = 99,
        CP_STR_REGIONAL_CODEPAGE_OWN          = 100,
        CP_STR_REGIONAL_LAYOUT_NONE           = 101,
        CP_STR_REGIONAL_COUNTRY_UNAVAILABLE   = 102,
        CP_STR_COUNTRY_UNITED_STATES          = 103,
        CP_STR_COUNTRY_CANADA_FRENCH          = 104,
        CP_STR_COUNTRY_LATIN_AMERICA          = 105,
        CP_STR_COUNTRY_RUSSIA                 = 106,
        CP_STR_COUNTRY_GREECE                 = 107,
        CP_STR_COUNTRY_NETHERLANDS            = 108,
        CP_STR_COUNTRY_BELGIUM                = 109,
        CP_STR_COUNTRY_FRANCE                 = 110,
        CP_STR_COUNTRY_SPAIN                  = 111,
        CP_STR_COUNTRY_HUNGARY                = 112,
        CP_STR_COUNTRY_YUGOSLAVIA             = 113,
        CP_STR_COUNTRY_ITALY                  = 114,
        CP_STR_COUNTRY_ROMANIA                = 115,
        CP_STR_COUNTRY_SWITZERLAND            = 116,
        CP_STR_COUNTRY_CZECHOSLOVAKIA         = 117,
        CP_STR_COUNTRY_AUSTRIA                = 118,
        CP_STR_COUNTRY_UNITED_KINGDOM         = 119,
        CP_STR_COUNTRY_DENMARK                = 120,
        CP_STR_COUNTRY_SWEDEN                 = 121,
        CP_STR_COUNTRY_NORWAY                 = 122,
        CP_STR_COUNTRY_POLAND                 = 123,
        CP_STR_COUNTRY_GERMANY                = 124,
        CP_STR_COUNTRY_PERU                   = 125,
        CP_STR_COUNTRY_MEXICO                 = 126,
        CP_STR_COUNTRY_CUBA                   = 127,
        CP_STR_COUNTRY_ARGENTINA              = 128,
        CP_STR_COUNTRY_BRAZIL                 = 129,
        CP_STR_COUNTRY_CHILE                  = 130,
        CP_STR_COUNTRY_COLOMBIA               = 131,
        CP_STR_COUNTRY_VENEZUELA              = 132,
        CP_STR_COUNTRY_MALAYSIA               = 133,
        CP_STR_COUNTRY_INTERNATIONAL_ENGLISH  = 134,
        CP_STR_COUNTRY_INDONESIA              = 135,
        CP_STR_COUNTRY_PHILIPPINES            = 136,
        CP_STR_COUNTRY_NEW_ZEALAND            = 137,
        CP_STR_COUNTRY_SINGAPORE              = 138,
        CP_STR_COUNTRY_THAILAND               = 139,
        CP_STR_COUNTRY_JAPAN                  = 140,
        CP_STR_COUNTRY_KOREA                  = 141,
        CP_STR_COUNTRY_VIETNAM                = 142,
        CP_STR_COUNTRY_CHINA                  = 143,
        CP_STR_COUNTRY_TAIWAN                 = 144,
        CP_STR_COUNTRY_TURKEY                 = 145,
        CP_STR_COUNTRY_INDIA                  = 146,
        CP_STR_COUNTRY_PORTUGAL               = 147,
        CP_STR_COUNTRY_LUXEMBOURG             = 148,
        CP_STR_COUNTRY_IRELAND                = 149,
        CP_STR_COUNTRY_ICELAND                = 150,
        CP_STR_COUNTRY_ALBANIA                = 151,
        CP_STR_COUNTRY_MALTA                  = 152,
        CP_STR_COUNTRY_FINLAND                = 153,
        CP_STR_COUNTRY_BULGARIA               = 154,
        CP_STR_COUNTRY_LITHUANIA              = 155,
        CP_STR_COUNTRY_LATVIA                 = 156,
        CP_STR_COUNTRY_ESTONIA                = 157,
        CP_STR_COUNTRY_BELARUS                = 158,
        CP_STR_COUNTRY_UKRAINE                = 159,
        CP_STR_COUNTRY_SERBIA                 = 160,
        CP_STR_COUNTRY_CROATIA                = 161,
        CP_STR_COUNTRY_CROATIA_2              = 162,
        CP_STR_COUNTRY_SLOVENIA               = 163,
        CP_STR_COUNTRY_BOSNIA_AND_HERZEGOVINA = 164,
        CP_STR_COUNTRY_NORTH_MACEDONIA        = 165,
        CP_STR_COUNTRY_CZECH_REPUBLIC         = 166,
        CP_STR_COUNTRY_SLOVAKIA               = 167,
        CP_STR_COUNTRY_MIDDLE_EAST            = 168,
        CP_STR_COUNTRY_ISRAEL                 = 169,
        CP_STR_TAB_SCREEN                     = 170,
        CP_STR_TAB_ANSI                       = 171,
        CP_STR_SCREEN_LINE1                   = 172,
        CP_STR_SCREEN_LINE2                   = 173,
        CP_STR_SCREEN_LINE3                   = 174,
        CP_STR_SCREEN_LABEL                   = 175,
        CP_STR_SCREEN_25                      = 176,
        CP_STR_SCREEN_43                      = 177,
        CP_STR_SCREEN_50                      = 178,
        CP_STR_ANSI_LINE1                     = 179,
        CP_STR_ANSI_LINE2                     = 180,
        CP_STR_ANSI_LINE3                     = 181,
        CP_STR_ANSI_LABEL                     = 182,
        CP_STR_ANSI_LOAD                      = 183,
        CP_STR_ANSI_DONT                      = 184,
        CP_STR_SCREEN_HELP                    = 185,

        CP_STR_TAB_AREA                       = 186,
        CP_STR_TAB_ZONE                       = 187,
        CP_STR_TAB_CLOCK                      = 188,
        CP_STR_TAB_SERVER                     = 189,
        CP_STR_TAB_DATETIME                   = 190,
        CP_STR_TIME_AREA_LINE1                = 191,
        CP_STR_TIME_AREA_LINE2                = 192,
        CP_STR_TIME_AREA_LINE3                = 193,
        CP_STR_TIME_AREA_LABEL                = 194,
        CP_STR_TIME_AREA_OTHER                = 195,
        CP_STR_TIME_ZONES_UNAVAILABLE         = 196,
        CP_STR_TIME_ZONE_LINE1                = 197,
        CP_STR_TIME_ZONE_LINE2                = 198,
        CP_STR_TIME_ZONE_LINE3                = 199,
        CP_STR_TIME_ZONE_LABEL                = 200,
        CP_STR_TIME_CLOCK_LINE1               = 201,
        CP_STR_TIME_CLOCK_LINE2               = 202,
        CP_STR_TIME_CLOCK_LINE3               = 203,
        CP_STR_TIME_CLOCK_LABEL               = 204,
        CP_STR_TIME_CLOCK_LOCAL               = 205,
        CP_STR_TIME_CLOCK_UTC                 = 206,
        CP_STR_TIME_SERVER_LINE1              = 207,
        CP_STR_TIME_SERVER_LINE2              = 208,
        CP_STR_TIME_SERVER_LINE3              = 209,
        CP_STR_TIME_SERVER_LABEL              = 210,
        CP_STR_TIME_SERVER_NONE               = 211,
        CP_STR_TIME_SERVER_START              = 212,
        CP_STR_TIME_SERVER_RESIDENT           = 213,
        CP_STR_TIME_SERVER_UNAVAILABLE        = 214,
        CP_STR_TIME_DATETIME_LINE1            = 215,
        CP_STR_TIME_DATETIME_LINE2            = 216,
        CP_STR_TIME_DATETIME_LINE3            = 217,
        CP_STR_TIME_DATE_LABEL                = 218,
        CP_STR_TIME_DAY                       = 219,
        CP_STR_TIME_MONTH                     = 220,
        CP_STR_TIME_YEAR                      = 221,
        CP_STR_TIME_TIME_LABEL                = 222,
        CP_STR_TIME_HOUR                      = 223,
        CP_STR_TIME_MINUTE                    = 224,
        CP_STR_TIME_SECOND                    = 225,
        CP_STR_TIME_ZONE_EMPTY                = 226,
        CP_STR_TIME_CLOCK_UNAVAILABLE         = 227,
        CP_STR_TIME_DATETIME_INVALID          = 228,
        CP_STR_TIME_DATETIME_FAILED           = 229,
        CP_STR_TIME_HELP                      = 230,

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