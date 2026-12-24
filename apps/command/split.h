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
 * @file split.h
 * @brief Where an internal command's name ends on a command line.
 *
 * Kept apart from the rest of the shell so that the unit tests compile them.
 */

#ifndef COMMAND_SPLIT_H
#define COMMAND_SPLIT_H

#include <stdbool.h>
#include <stddef.h>

/**
 * How long the name of an internal command at the start of @p command is: up to a blank, or the first of the
 * delimiters that MS-DOS lets follow a name directly, . " / \ [ ] : + = ; and ,. ECHO.TXT is ECHO with .TXT after
 * it, CD\DOS is CD with \DOS after it. A letter followed by a colon is a drive, no name, and gives 0.
 */
size_t internal_name_length(const char *command);

/**
 * Whether the first @p length characters of @p command, an internal command's name of @p name_length followed by
 * more, are a program's name instead: the name and a program's extension, .COM, .EXE, .BAT or .BTM, as CANCEL.BTM.
 * Such a word runs the program when there is one, and the internal command otherwise.
 */
bool names_program(const char *command, size_t name_length, size_t length);

#endif  // COMMAND_SPLIT_H