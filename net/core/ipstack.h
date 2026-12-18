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
 * @file ipstack.h
 * @brief The kernel's TCP/IP stack: the protocols beside it, over the cards drivers add, configured from NET.CFG
 * (D129).
 */

#ifndef DOS64_NET_CORE_IPSTACK_H
#define DOS64_NET_CORE_IPSTACK_H

#include <dos64/driver.h>
#include <net/stack.h>

/** Tells the stack of a card the kernel added, which it configures from NET.CFG. */
void ipstack_interface_added(dos64_net_device *device);

/** Tells the stack a card went away. */
void ipstack_interface_removed(dos64_net_device *device);

/** Starts the stack, if it has not started. */
void ipstack_start(void);

/** The kernel's stack, started. */
net_stack *ipstack_stack(void);

/** Resolves a host name, or a dotted address: how many addresses were written, or a negated DOS64_E_* code. */
int64_t ipstack_resolve(const char *name, uint32_t *addresses, uint32_t count);

/** This machine's name: NET.CFG's HOST_NAME, or DOS64. */
const char *ipstack_host_name(void);

/** Registers the network's system calls. */
void ipstack_syscalls_init(void);

#endif  // DOS64_NET_CORE_IPSTACK_H