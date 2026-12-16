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
 * @file mouse.h
 * @brief The mouse syscalls' part in the life of programs: their event handlers and their cursor.
 */

#ifndef DOS64_KERNEL_PROC_MOUSE_H
#define DOS64_KERNEL_PROC_MOUSE_H

#include <stdint.h>

/** At a safe point: calls the program's event handler when what it waits for happened. */
void mouse_deliver(void);

/** A program ended: its event handler goes, and the cursor it showed. */
void mouse_process_ended(uint64_t process_id);

#endif  // DOS64_KERNEL_PROC_MOUSE_H