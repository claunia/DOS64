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
 * @file packet.h
 * @brief Packet channels: raw Ethernet frames on a card under an address of their own, for the VDM (D132).
 */

#ifndef DOS64_NET_CORE_PACKET_H
#define DOS64_NET_CORE_PACKET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Gives a frame on interface @p index, received or sent by the kernel's stack, to the channels it is for, but channel
 * @p except, or -1: false when it was for one of them alone, so it goes nowhere else.
 */
bool packet_deliver(int index, const uint8_t *frame, size_t length, int except);

/** Stops the channels of an interface taken away. */
void packet_interface_removed(int index);

/** Closes the channels of a program that ended. */
void packet_process_ended(uint64_t owner);

/** Registers the packet channel system calls. */
void packet_syscalls_init(void);

#endif  // DOS64_NET_CORE_PACKET_H