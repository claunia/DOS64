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
 * @file usage.h
 * @brief What `name /?` shows of each internal command: its usage, as MS-DOS's commands showed theirs (D192).
 */

#ifndef DOS64_COMMAND_USAGE_H
#define DOS64_COMMAND_USAGE_H

#include <stddef.h>

/** The usage of internal command @p name, any case, as lines ending in \n; NULL for a name it does not know. */
const char *usage_text(const char *name);

/** The name of usage entry @p index, for the tests; NULL past the last. */
const char *usage_name(size_t index);

#endif  // DOS64_COMMAND_USAGE_H