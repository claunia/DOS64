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
 * @file append.h
 * @brief APPEND's directories for opening, searching for and running files (D179).
 */

#ifndef DOS64_KERNEL_PROC_APPEND_H
#define DOS64_KERNEL_PROC_APPEND_H

#include <stdbool.h>
#include <stddef.h>

/**
 * Finds @p path's name in APPEND's directories: true with the first path where it is, or for a wildcard the first
 * directory's, in @p found. @p searching is for finding files and running programs, which /X asks for.
 */
bool append_find(const char *path, bool searching, char *found, size_t size);

/** Registers DOS64_SYS_SET_APPEND and DOS64_SYS_GET_APPEND. */
void append_syscalls_init(void);

#endif  // DOS64_KERNEL_PROC_APPEND_H