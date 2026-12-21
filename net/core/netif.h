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
 * @file netif.h
 * @brief The kernel's network interfaces: the cards loadable drivers add (D128).
 */

#ifndef DOS64_NET_CORE_NETIF_H
#define DOS64_NET_CORE_NETIF_H

#include <dos64/driver.h>
#include <net/netcfg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NETIF_MAX       8
#define NETIF_FRAME_MAX 1536  ///< An Ethernet frame of 1500 bytes of payload, with its header and a VLAN tag.

/** What an interface has done since it was added. */
typedef struct
{
    uint64_t rx_packets;
    uint64_t rx_bytes;
    uint64_t rx_dropped;
    uint64_t tx_packets;
    uint64_t tx_bytes;
    uint64_t tx_errors;
    uint64_t tx_dropped;
} netif_stats;

/** Called with each frame an interface receives, which is only valid during the call. */
typedef void (*netif_receiver)(int index, const uint8_t *frame, size_t length);

/** NET.CFG from the boot drive's \DOS64, read when the first card is added, or the defaults. */
const netcfg *netif_config(void);

/**
 * Reads NET.CFG from the boot drive's \DOS64 again into @p config, the defaults when it is not there, without logging
 * its errors, which netif_config() logged: as the 802.11 layer does for each Wi-Fi device added, so that networks saved
 * since DOS64 started are joined (D296). False when it is not there or cannot be read.
 */
bool netif_read_config(netcfg *config);

/** Sets what receives the frames: the stack. */
void netif_set_receiver(netif_receiver receiver);

/** The interface @p index, or NULL. */
dos64_net_device *netif_get(int index);

/** Whether its link is up, and its counters. */
bool               netif_carrier(int index);
const netif_stats *netif_stats_of(int index);

/**
 * Sends a frame on interface @p index; while the card has no room it waits in a short queue, and is dropped when that
 * is full. False when it is dropped or there is no such interface.
 */
bool netif_transmit(int index, const void *frame, size_t length);

/** As netif_transmit(), for a packet channel's frame, which goes on the wire. */
bool netif_transmit_raw(int index, const void *frame, size_t length);

/** Gives a packet channel's frame to the kernel's stack, as if interface @p index had received it. */
void netif_deliver(int index, const void *frame, size_t length);

/** Asks for interface @p index to receive every frame, or stops asking: it is promiscuous while one asks. */
void netif_set_promiscuous(int index, bool on);

#endif  // DOS64_NET_CORE_NETIF_H