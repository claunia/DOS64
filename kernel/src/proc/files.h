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
 * @file files.h
 * @brief The file handle syscalls: opening, reading, writing, seeking and closing files and devices.
 */

#ifndef DOS64_KERNEL_PROC_FILES_H
#define DOS64_KERNEL_PROC_FILES_H

#include <stddef.h>
#include <stdint.h>

/** Reads from a handle of the running process into kernel or checked program memory. */
int64_t files_read(int64_t handle, void *buffer, size_t length);

/** Writes to a handle of the running process. */
int64_t files_write(int64_t handle, const void *buffer, size_t length);

/** Registers the file handle syscalls. */
void files_init(void);

#endif  // DOS64_KERNEL_PROC_FILES_H