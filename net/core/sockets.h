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
 * @file sockets.h
 * @brief Sockets: programs' TCP streams and UDP datagrams, on the kernel's stack (D130).
 */

#ifndef DOS64_NET_CORE_SOCKETS_H
#define DOS64_NET_CORE_SOCKETS_H

#include <stdbool.h>
#include <stdint.h>

/** Closes the sockets of a program that ended. */
void sockets_process_ended(uint64_t owner);

/** Whether a program's stream socket is bound to @p port, which no connection may then come from. */
bool sockets_port_bound(uint16_t port);

/** Registers the socket system calls. */
void sockets_syscalls_init(void);

#endif  // DOS64_NET_CORE_SOCKETS_H