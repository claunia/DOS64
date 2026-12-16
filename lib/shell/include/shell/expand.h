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
 * @file expand.h
 * @brief Variable expansion in 4DOS commands: environment variables, batch parameters, internal variables and
 * functions.
 *
 * The forms are %%, which is %; %0 to %9; %n& and %&, the parameters from n (1 for %&) on; %$, all of them; %#, how
 * many; %?, the internal variable "?" (the last exit code); %name%, %name, ending at the first character no name has,
 * and %[name]; %_name, an internal variable; and
 * %@name[arguments], a function, whose arguments are expanded first. Within back quotes nothing is expanded. What an
 * environment variable holds is expanded in turn, as 4DOS's nested expansion does, unless shell_values says flat; a
 * variable that names itself, however deep, is too complex.
 */

#ifndef DOS64_SHELL_EXPAND_H
#define DOS64_SHELL_EXPAND_H

#include <stdbool.h>
#include <stddef.h>

#include <shell/parse.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Where the values come from. Each writes into @p out (@p size bytes, terminated) and says whether it knew. */
    typedef struct
    {
        void *context;

        /** An environment variable, or an alias-free name of one. */
        bool (*variable)(void *context, const char *name, size_t length, char *out, size_t size);

        /** Batch parameter @p n, from 0; false past the last. */
        bool (*parameter)(void *context, unsigned n, char *out, size_t size);

        /** How many parameters there are, %0 not counted. */
        unsigned (*parameter_count)(void *context);

        /** An internal variable, %_name, without its _; but %? is "?", %?? "??" and %_? "_?". */
        bool (*internal)(void *context, const char *name, size_t length, char *out, size_t size);

        /** A function, %@name[arguments], its arguments already expanded. */
        bool (*function)(void *context, const char *name, size_t length, const char *arguments, char *out, size_t size);

        /**
         * A one-letter variable, such as FOR's %p, that comes before longer names starting with it: %path is then
         * %p's value followed by "ath", as in 4DOS. Optional.
         */
        bool (*single)(void *context, char letter, char *out, size_t size);

        /** SETDOS /X-4: what variables hold is not expanded again. */
        bool flat;
    } shell_values;

    /**
     * Expands the variables of a command's text into @p out (@p size bytes, terminated). SHELL_TOO_COMPLEX when the
     * result does not fit, SHELL_UNBALANCED for a %@name[ without its ].
     */
    shell_status shell_expand(const char *text, size_t length, const shell_syntax *syntax, const shell_values *values,
                              char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SHELL_EXPAND_H