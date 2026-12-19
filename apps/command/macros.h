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
 * @file macros.h
 * @brief DOSKEY's macros as COMMAND.COM's aliases: the $ codes of a macro turned into the shell's own forms, and back.
 */

#ifndef COMMAND_MACROS_H
#define COMMAND_MACROS_H

#include <stdbool.h>
#include <stddef.h>

/**
 * Writes macro text @p text as alias text: $1 to $9 as %1 to %9, $* as %$, $T as @p separator, $G as >, $L as <,
 * $B as |, $$ as $; any other $ stays. False when @p size is too small.
 */
bool macro_to_alias(const char *text, char separator, char *out, size_t size);

/** Writes alias text @p text as macro text, the other way; % followed by anything else stays. */
bool macro_from_alias(const char *text, char separator, char *out, size_t size);

#endif  // COMMAND_MACROS_H