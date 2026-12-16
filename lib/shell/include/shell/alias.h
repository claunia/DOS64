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
 * @file alias.h
 * @brief 4DOS alias parameters: an alias's value with the arguments it was given put in.
 *
 * In the value, %0 is the alias's name, %1 to %127 its arguments, %n& the arguments from the nth on and %& all of
 * them. When the value names none of them, the arguments follow it. Everything else, %% and variables included, is
 * left for the expansion of the command that results.
 */

#ifndef DOS64_SHELL_ALIAS_H
#define DOS64_SHELL_ALIAS_H

#include <stddef.h>

#include <shell/parse.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SHELL_ALIAS_PARAMETERS 128

    /**
     * Writes @p value with the alias parameters replaced by @p arguments (split at blanks, quotes kept) and @p name
     * as %0, into @p out (@p size bytes). SHELL_TOO_COMPLEX when it does not fit.
     */
    shell_status shell_alias_arguments(const char *name, const char *value, const char *arguments, char *out,
                                       size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SHELL_ALIAS_H