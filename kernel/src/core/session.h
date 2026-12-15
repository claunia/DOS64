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
 * @file session.h
 * @brief A temporary interactive session on the console, until there is a shell.
 */

#ifndef DOS64_KERNEL_CORE_SESSION_H
#define DOS64_KERNEL_CORE_SESSION_H

/** Runs the test prompt on CON forever. */
_Noreturn void session_run(void);

#endif  // DOS64_KERNEL_CORE_SESSION_H