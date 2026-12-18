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
 * @file redirect.h
 * @brief What the kernel gives a loadable network redirector, such as SMB.SYS (D147).
 */

#ifndef DOS64_NET_CORE_REDIRECT_H
#define DOS64_NET_CORE_REDIRECT_H

/** Registers NET's system calls, which go to the redirector a driver registers, or fail without one. */
void redirect_syscalls_init(void);

#endif  // DOS64_NET_CORE_REDIRECT_H