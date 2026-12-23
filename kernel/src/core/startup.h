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
 * @file startup.h
 * @brief The start-up sequence after the kernel is ready: CONFIG.SYS, then the shell.
 *
 * Called once from kernel_entry, when the console and the drives are up.
 */

#ifndef DOS64_KERNEL_CORE_STARTUP_H
#define DOS64_KERNEL_CORE_STARTUP_H

/** Reads \CONFIG.SYS from the boot drive and applies what it says. */
void startup_config(void);

/** The computer's name on networks: CONFIG.SYS's HOSTNAME=, or DOS64 without one (D390). */
const char *startup_host_name(void);

/**
 * Runs SHELL=, by default \COMMAND.COM /P on the boot drive, with the first program's environment. When there is none
 * or it ends, it says why and asks for the command interpreter to start instead, as DOS did; it never returns.
 */
_Noreturn void startup_shell(void);

#endif  // DOS64_KERNEL_CORE_STARTUP_H