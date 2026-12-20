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
 * @file directives.h
 * @brief COMMAND.INI's directives, which COMMAND.COM applies and CONFIGURE shows: each with its kind, the values it
 * takes, its default and what it does.
 */

#ifndef DOS64_SHELL_DIRECTIVES_H
#define DOS64_SHELL_DIRECTIVES_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum
    {
        SHELL_DIRECTIVE_BOOL,       ///< Yes, No, On, Off, 1 or 0.
        SHELL_DIRECTIVE_NUMBER,     ///< A number from low to high.
        SHELL_DIRECTIVE_CHAR,       ///< A character, or its code in decimal; not | < > , = or a blank.
        SHELL_DIRECTIVE_SEPARATOR,  ///< A character, or Auto for the country's.
        SHELL_DIRECTIVE_STRING,     ///< Text, all of what follows the =.
        SHELL_DIRECTIVE_CHOICE,     ///< One of choices.
        SHELL_DIRECTIVE_IGNORED,    ///< 4DOS's, for hardware and systems DOS64 is not: accepted and left.
    } shell_directive_kind;

    /** A value a directive takes, and what it does. */
    typedef struct
    {
        const char *value;
        const char *help;
    } shell_directive_choice;

    typedef struct
    {
        const char                   *name;
        shell_directive_kind          kind;
        long                          low, high;  ///< Numbers.
        const shell_directive_choice *choices;    ///< Choices, and switches' Yes and No.
        unsigned                      choice_count;
        const char *default_value;  ///< As COMMAND.INI would give it; NULL when it depends on the system.
        const char *help;           ///< What it does, and its default when that depends on the system.
    } shell_directive;

    /** A directive's value, parsed. */
    typedef struct
    {
        bool     yes;     ///< Switches.
        long     number;  ///< Numbers.
        char     c;       ///< Characters, and separators, 0 for Auto.
        unsigned choice;  ///< The index of the choice.
    } shell_directive_value;

    extern const shell_directive shell_directives[];
    extern const size_t          shell_directive_count;

    /** The directive called @p name, in any case: NULL when 4DOS never had it. */
    const shell_directive *shell_directive_find(const char *name);

    /** Parses @p value as @p directive takes it, into @p out: false when it is not one. */
    bool shell_directive_parse(const shell_directive *directive, const char *value, shell_directive_value *out);

#ifdef __cplusplus
}
#endif

#endif /* DOS64_SHELL_DIRECTIVES_H */