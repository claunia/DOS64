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
 * @file redirect.h
 * @brief Redirection in a 4DOS command: what it is, and the command without it.
 *
 * The forms are <file, >file, >>file, >&file and >>&file (standard error too), >&>file and >>&>file (standard error
 * only), and ! after them (>!file) to overwrite despite NoClobber. A file name may be quoted. Quotes, back quotes and
 * the escape character protect what they hold.
 */

#ifndef DOS64_SHELL_REDIRECT_H
#define DOS64_SHELL_REDIRECT_H

#include <stdbool.h>
#include <stddef.h>

#include <shell/parse.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SHELL_PATH_MAX 260

    typedef struct
    {
        char input[SHELL_PATH_MAX];   ///< <: empty when not redirected.
        char output[SHELL_PATH_MAX];  ///< > or >>: empty when not redirected.
        char errors[SHELL_PATH_MAX];  ///< >&> or >>&>: standard error alone.
        bool append;                  ///< >> rather than >.
        bool errors_append;           ///< >>&> rather than >&>.
        bool errors_too;              ///< >& or >>&: standard error goes to the output file as well.
        bool clobber;                 ///< ! : overwrite even with NoClobber.
    } shell_redirection;

    /**
     * Finds and removes the redirections of a command's text. The rest, with the redirections replaced by nothing,
     * goes to @p rest (@p size bytes, terminated). SHELL_UNBALANCED for a quote left open, SHELL_EMPTY for a
     * redirection without a file name, SHELL_TOO_COMPLEX when a name or the rest does not fit.
     */
    shell_status shell_redirections(const char *text, size_t length, const shell_syntax *syntax, char *rest,
                                    size_t size, shell_redirection *redirection);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SHELL_REDIRECT_H