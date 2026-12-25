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
 * @file settings.h
 * @brief PMSET's switches, and CONFIG.SYS's POWERSAVE line it writes (D406).
 *
 * Portable: PMSET uses it on DOS64, and the host tests check it.
 */

#ifndef DOS64_PMSET_SETTINGS_H
#define DOS64_PMSET_SETTINGS_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define PMSET_MOST 1440  ///< The most minutes a time takes: a day.

    /** The four times, in minutes; 0 for never. */
    typedef struct
    {
        unsigned disk, monitor, sleep, off;
    } pmset_minutes;

    /** What pmset_switch() made of an argument. */
    typedef enum
    {
        PMSET_OK,
        PMSET_BAD_SWITCH,  ///< Not one of PMSET's switches.
        PMSET_BAD_TIME,    ///< One of them, with no time, or one that is not 0 to PMSET_MOST minutes or OFF.
    } pmset_result;

    /** A time: minutes, 0 to PMSET_MOST, or OFF for 0. False when it is neither. */
    bool pmset_parse_time(const char *text, unsigned *minutes);

    /** Takes one argument, /DISK:, /MONITOR:, /SLEEP: or /OFF: and a time, in any case, into @p minutes. */
    pmset_result pmset_switch(const char *argument, pmset_minutes *minutes);

    /** The POWERSAVE line for @p minutes, without its end, in @p out: empty when every time is never. */
    void pmset_line(const pmset_minutes *minutes, char *out, size_t size);

    /**
     * CONFIG.SYS's text with @p line as its POWERSAVE line in the part every menu item runs: the last such line it has
     * replaced and the others there taken out, or, without one, the line added before the first block, at the end
     * when there is none. An empty @p line takes them out. Every other line is kept as it was, with the file's ends
     * of lines. @p overridden tells whether a block of its own has a POWERSAVE line, which applies instead when its
     * item is chosen. A new text, with its length in @p out_length, which the caller frees; NULL without memory.
     */
    char *pmset_edit_config(const char *text, size_t length, const char *line, size_t *out_length, bool *overridden);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_PMSET_SETTINGS_H