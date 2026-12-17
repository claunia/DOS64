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
 * @file dirs.h
 * @brief The directory and name syscalls: searches, directories, renaming, deleting, attributes and true names.
 */

#ifndef DOS64_KERNEL_PROC_DIRS_H
#define DOS64_KERNEL_PROC_DIRS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Registers the directory syscalls. */
void dirs_init(void);

/**
 * The path as the volume has it, each name the entry's long name or, with @p short_names, its short one; a last name
 * that does not exist yet stays as given. What DOS64_SYS_TRUENAME and DOS64_SYS_SHORT_NAME give.
 */
int64_t dirs_true_path(const char *path, bool short_names, char *out, size_t size);

/** Closes the searches a process left open. */
void dirs_process_ended(uint64_t process_id);

#endif  // DOS64_KERNEL_PROC_DIRS_H