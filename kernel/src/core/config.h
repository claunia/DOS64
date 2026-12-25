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
 * @file config.h
 * @brief The CONFIG.SYS parser: lines, menus, and which lines apply to the chosen menu item.
 *
 * Portable: the kernel uses it at start-up, and the host tests check it. It reads the text in place and allocates
 * nothing.
 */

#ifndef DOS64_CONFIG_CONFIG_H
#define DOS64_CONFIG_CONFIG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <nls/codepage.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** The directives of CONFIG.SYS. */
    typedef enum
    {
        CONFIG_NONE,     ///< A blank line or a comment.
        CONFIG_UNKNOWN,  ///< A word that is no directive.
        CONFIG_BLOCK,    ///< A block header: [MENU], [COMMON] or [name].
        CONFIG_BREAK,
        CONFIG_BUFFERS,
        CONFIG_COUNTRY,
        CONFIG_DEVICE,  ///< DEVICE and DEVICEHIGH.
        CONFIG_DOS,
        CONFIG_FILES,
        CONFIG_INCLUDE,
        CONFIG_INSTALL,  ///< INSTALL and INSTALLHIGH.
        CONFIG_LASTDRIVE,
        CONFIG_MENUCOLOR,
        CONFIG_MENUDEFAULT,
        CONFIG_MENUITEM,
        CONFIG_NUMLOCK,
        CONFIG_SET,
        CONFIG_SHELL,
        CONFIG_STACKS,
        CONFIG_SUBMENU,
        CONFIG_SWITCHES,
        CONFIG_TZ,         ///< TZ and TIMEZONE: the time zone, by IANA's name (D255).
        CONFIG_RTC,        ///< RTC=LOCAL or UTC: what the hardware clock holds (D255).
        CONFIG_MOUSE,      ///< MOUSE=across,down,threshold,profile: the mouse's speed (D272).
        CONFIG_HOSTNAME,   ///< HOSTNAME=name: the computer's name on networks (D390).
        CONFIG_IFS,        ///< IFS=file parameters: a file system driver, in order with DEVICE= (D392).
        CONFIG_POWERSAVE,  ///< POWERSAVE=DISK:m,MONITOR:m,SLEEP:m,OFF:m: the power timers, in minutes (D406).

        // DR-DOS's: labels, jumps and subroutines, messages, and choices.
        CONFIG_LABEL,  ///< :name, its name in name.
        CONFIG_GOTO,
        CONFIG_GOSUB,
        CONFIG_RETURN,
        CONFIG_EXIT,
        CONFIG_ECHO,
        CONFIG_CLS,
        CONFIG_CPOS,
        CONFIG_TIMEOUT,
        CONFIG_SWITCH,
        CONFIG_CHAIN,  ///< DR-DOS's: goes on with another CONFIG.SYS file.
    } config_directive;

    /** One line of CONFIG.SYS. Its strings point into the text, which must outlive it; they are not terminated. */
    typedef struct
    {
        config_directive directive;
        const char      *name;  ///< The directive's word as written, or the block's name.
        size_t           name_length;
        const char      *value;  ///< What follows the directive and its = or blanks, without trailing blanks.
        size_t           value_length;
        bool             ask;     ///< A ? asked to confirm the line: DEVICE?= or ?DEVICE=.
        const char      *prompt;  ///< The DR-DOS ?"text" before the directive, or NULL.
        size_t           prompt_length;
        unsigned         number;  ///< The line's number, from 1.
    } config_line;

    /** Reads one line, @p length bytes without its end, numbered @p number. */
    void config_parse_line(const char *text, size_t length, unsigned number, config_line *line);

    /** The directive named by a word, of @p length bytes, case-insensitively. */
    config_directive config_directive_of(const char *word, size_t length);

#define CONFIG_MENU_ITEMS 9  ///< As in MS-DOS: items 1 to 9.
#define CONFIG_NAME_MAX   64

    /** An item of a menu: a block to run, or a submenu to show. */
    typedef struct
    {
        char name[CONFIG_NAME_MAX];  ///< The block, or the submenu's block.
        char text[CONFIG_NAME_MAX];  ///< What the menu shows; the name when the line gives none.
        bool submenu;
    } config_menu_item;

    /** A menu block: [MENU], or a block a SUBMENU names. */
    typedef struct
    {
        config_menu_item items[CONFIG_MENU_ITEMS];
        unsigned         count;
        unsigned         default_item;  ///< Its index; 0 when MENUDEFAULT names none.
        int              timeout;       ///< Seconds to wait before taking the default, or -1 to wait for ever.
        uint8_t          foreground;    ///< MENUCOLOR, 7 and 0 when not given.
        uint8_t          background;
        int              numlock;  ///< 1 on, 0 off, -1 unchanged.
    } config_menu;

    /** Reads the menu block called @p block, such as "MENU". False when the text has no such block. */
    bool config_read_menu(const char *text, size_t length, const char *block, config_menu *menu);

    /** Called by config_walk() for each line that applies, in order; return false to stop. */
    typedef bool (*config_visit)(void *context, const config_line *line);

    /**
     * Visits, in order, the lines that apply when @p chosen is the menu item picked, or NULL without a menu: those
     * before any block, those of [COMMON] blocks, and those of the chosen block, with the blocks it INCLUDEs in place
     * of the INCLUDE lines. Menu lines, block headers, blank lines and comments are not visited.
     */
    void config_walk(const char *text, size_t length, const char *chosen, config_visit visit, void *context);

    /**
     * For SWITCH label1,label2,...: which of @p options the user picks, from 1, or 0 to carry on after the line.
     */
    typedef unsigned (*config_choose)(void *context, const config_line *line, unsigned options);

    /**
     * config_walk() with DR-DOS's flow: GOTO and GOSUB jump to a :label anywhere in the text, RETURN goes back after
     * the GOSUB, EXIT ends the walk, and SWITCH asks @p choose, then GOSUBs to the label picked. ECHO, CLS, CPOS and
     * TIMEOUT are visited for the caller to carry out. A missing label is passed over, and the walk ends after many
     * lines, so that a loop cannot hang start-up.
     */
    void config_walk_with(const char *text, size_t length, const char *chosen, config_visit visit, config_choose choose,
                          void *context);

    /**
     * Finds the first line, in any block, with @p directive: for what must be known before any block is chosen, such
     * as SWITCHES. False when there is none.
     */
    bool config_find(const char *text, size_t length, config_directive directive, config_line *line);

    /** A number value, decimal. False when the value is not one, or does not fit. */
    bool config_number(const config_line *line, unsigned *number);

    /** MOUSE='s settings; each is 0 when the line leaves it out. */
    typedef struct
    {
        unsigned across, down, threshold;  ///< The sensitivity, 1 to 100, 50 normal.
        unsigned profile;                  ///< The acceleration profile, 1 to 4.
    } config_mouse_settings;

    /**
     * MOUSE=across,down,threshold,profile, each number left out to keep its default, as MOUSE=,,,3. False when one is
     * not a number in its range, or there are more than four.
     */
    bool config_mouse(const config_line *line, config_mouse_settings *settings);

    /** POWERSAVE='s settings, in minutes; 0 for never, as for a time left out. */
    typedef struct
    {
        unsigned disk, monitor, sleep, off;
    } config_powersave_settings;

#define CONFIG_POWERSAVE_MOST 1440  ///< The most minutes a POWERSAVE= time takes: a day.

    /**
     * POWERSAVE=DISK:m,MONITOR:m,SLEEP:m,OFF:m, in any order, with commas or blanks between, each time in minutes, 0 or
     * OFF for never, and those left out never. False for a name that is none of them, one given twice, or a time that
     * is not a number up to CONFIG_POWERSAVE_MOST or OFF.
     */
    bool config_powersave(const config_line *line, config_powersave_settings *settings);

    /** An ON or OFF value. False when it is neither. */
    bool config_on_off(const config_line *line, bool *on);

    /**
     * The line with @p directive that applies when @p chosen is the menu item picked, or NULL before one is: the last
     * one the walk visits, as each overrides the one before. The walk asks nothing, so SWITCH carries on after its
     * line, and a line only a SWITCH reaches is not found. False when none applies.
     */
    bool config_last(const char *text, size_t length, const char *chosen, config_directive directive,
                     config_line *line);

    /**
     * The COUNTRY line that applies when @p chosen is the menu item picked, or NULL before one is: the last one the
     * walk visits, as each overrides the one before. The walk asks nothing, so SWITCH carries on after its line, and a
     * COUNTRY line only a SWITCH reaches is not found. False when none applies.
     */
    bool config_country(const char *text, size_t length, const char *chosen, config_line *line);

    /**
     * Reads a COUNTRY=country[,[code page][,file]] value: the code page is 0 when not given, and the file, when there
     * is one, is what follows the second comma. False when it is not one, or the country is not 1 to 999.
     */
    bool config_parse_country(const config_line *line, unsigned *country, unsigned *codepage, const char **file,
                              size_t *file_length);

#define CONFIG_HOST_NAME_MAX 63  ///< A DNS label's longest.

    /**
     * Reads a HOSTNAME=name value into @p name, of @p size bytes: false unless it is a DNS label, 1 to 63 letters,
     * digits and hyphens that neither start nor end with a hyphen (RFC 1123), kept as written.
     */
    bool config_host_name(const config_line *line, char *name, size_t size);

    /**
     * Converts the text to UTF-8 a line at a time, as COMMAND reads its lines (D057): a line that is valid UTF-8 is
     * kept as it is, and any other line is all text of @p codepage, its pairs included in a double-byte code page
     * when their pairs are registered (437 when NULL). @p out needs room for 3 bytes a byte of the text; the result
     * is not terminated. @return Its length.
     */
    size_t config_to_utf8(const char *text, size_t length, const nls_codepage *codepage, char *out);

    /** Whether a name of @p length bytes is @p word, case-insensitively. */
    bool config_name_is(const char *name, size_t length, const char *word);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_CONFIG_CONFIG_H