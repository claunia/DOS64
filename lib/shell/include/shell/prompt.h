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
 * @file prompt.h
 * @brief The prompt's $ codes, as COMMAND.COM shows them and CONFIGURE previews them: the text a prompt makes from the
 * values the caller gives.
 */

#ifndef DOS64_SHELL_PROMPT_H
#define DOS64_SHELL_PROMPT_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** What the codes show. */
    typedef struct
    {
        int         drive;                      ///< The current drive, 0 for A:.
        const char *directory;                  ///< Its current directory, as C:\DOS64.
        const char *short_date;                 ///< $d's date, without its day: in the country's form, as 12-20-26.
        unsigned    year, month, day, weekday;  ///< weekday from 0, Sunday.
        unsigned    hour, minute, second;
        int         exit_code;    ///< $R.
        const char *user;         ///< $U, LOGINNAME's value; NULL for none.
        unsigned    version;      ///< $V: the major version in the high byte.
        int         level;        ///< $Z: 0 for the permanent shell.
        int         stack_depth;  ///< $+: the directories PUSHD saved.

        /** $X's directory of another drive, in @p out: false when it has none. NULL to show nothing. */
        bool (*directory_of)(void *context, int drive, char *out, size_t size);
        void *context;
    } shell_prompt_values;

    /**
     * Writes the text @p prompt shows into @p out, NUL-terminated and cut to fit @p size: its $ codes replaced, $_ a
     * line end, $E an escape, $H a backspace that rubs out, as "\b \b". A $ before a character that is not a code is
     * kept with it. The length written.
     */
    size_t shell_prompt_format(const char *prompt, const shell_prompt_values *values, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* DOS64_SHELL_PROMPT_H */