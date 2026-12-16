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
 * @file functions.h
 * @brief 4DOS's variable functions that need nothing from the system: strings, numbers and dates.
 *
 * The arguments come expanded and separated by commas; a function whose last argument is a string takes the rest of
 * the arguments as it, commas and all. Separator lists for @WORD, @WORDS, @FIELD and @CAPS are given in double quotes.
 * Dates are mm-dd-yy, or yyyy-mm-dd when they start with a four-digit year, with -, / or . between the parts; two-digit
 * years are 1980 to 2079. @DATE and @MAKEDATE count days from 1 January 1980.
 */

#ifndef DOS64_SHELL_FUNCTIONS_H
#define DOS64_SHELL_FUNCTIONS_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum
    {
        SHELL_FUNCTION_OK,
        SHELL_FUNCTION_UNKNOWN,   ///< Not one of these functions.
        SHELL_FUNCTION_SYNTAX,    ///< Arguments missing or not valid.
        SHELL_FUNCTION_TOO_LONG,  ///< The result does not fit.
        SHELL_FUNCTION_DIVIDE,    ///< @EVAL divided by zero.
        SHELL_FUNCTION_OVERFLOW,  ///< @EVAL overflowed.
    } shell_function_status;

    typedef struct
    {
        unsigned eval_min, eval_max;  ///< The decimals @EVAL shows.
        void    *context;

        /** A random number from @p low to @p high, for @RANDOM. */
        long long (*random)(void *context, long long low, long long high);
    } shell_function_options;

    /** Works out the function @p name (without its @) on @p arguments into @p out. */
    shell_function_status shell_function(const char *name, size_t length, const char *arguments,
                                         const shell_function_options *options, char *out, size_t size);

    /**
     * The order of dates the country writes, which shell_parse_date() reads them in: 0 for month, day, year, 1 for
     * day, month, year, and 2 for year, month, day. A four-digit first number is always a year.
     */
    extern int shell_date_order;

    /** The country's date separator, which @MAKEDATE writes; 0 for -. */
    extern char shell_date_separator;

    /** Reads a date as the functions take it; false when it is not one. */
    bool shell_parse_date(const char *text, int *year, int *month, int *day);

    /** Days from 1 January 1970 to a date of the Gregorian calendar, negative before. */
    long long shell_days(int year, int month, int day);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SHELL_FUNCTIONS_H