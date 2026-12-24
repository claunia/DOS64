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
 * @file view.h
 * @brief DEBUG's full-screen view (.VIEW, D379): what debug.c calls of it.
 */

#ifndef DOS64_DEBUG_VIEW_H
#define DOS64_DEBUG_VIEW_H

#include <stdbool.h>
#include <stdint.h>

#include <dos64.h>

/** .VIEW: shows the full-screen view until it is left. False when @p args is not empty. */
bool view_command(const char *args);

/**
 * Loads a program to debug, as dos64_debug_load(): while the view takes DEBUG's output for its output pane, the
 * program is given the console as its standard output, not that.
 */
int64_t view_debug_load(const char *path, const char *command_line, dos64_debug_registers *registers);

#endif  // DOS64_DEBUG_VIEW_H