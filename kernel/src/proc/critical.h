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
 * @file critical.h
 * @brief Critical errors: what INT 24h was, a drive or device that fails and a choice of what to do.
 */

#ifndef DOS64_KERNEL_PROC_CRITICAL_H
#define DOS64_KERNEL_PROC_CRITICAL_H

#include <stdbool.h>
#include <stdint.h>

/**
 * Notes where the running syscall met a critical error, before it returns the error: a drive (0 for A:) or a device,
 * whether it was writing, and what the syscall should return when the answer is Ignore.
 */
void critical_note(int drive, const char *device, bool writing, int64_t ignored);

/**
 * Notes that the running call met a sharing or lock violation that DOS made a critical error: an open in compatibility
 * mode meeting another mode, or a file in compatibility mode reading or writing a range another program locked. Abort,
 * Retry or Fail answer it; there is no Ignore.
 */
void critical_note_sharing(int drive, bool writing);

/** Installs the check the syscall dispatcher runs on failed syscalls. */
void critical_init(void);

#endif  // DOS64_KERNEL_PROC_CRITICAL_H