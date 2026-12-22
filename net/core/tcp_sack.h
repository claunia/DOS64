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
 * @file tcp_sack.h
 * @brief TCP's scoreboard (RFC 6675): what the peer told with SACK it holds, what is lost, and what goes next.
 *
 * Pure functions over a net_tcp_scoreboard, so that the host's tests drive them with scripted ACKs. Sequence numbers
 * name a byte; a range's end, HighData, HighRxt and RescueRxt here are the byte after the last one, which makes
 * RFC 6675's "S <= HighRxt" read "S < high_rxt".
 */

#ifndef DOS64_NET_CORE_TCP_SACK_H
#define DOS64_NET_CORE_TCP_SACK_H

#include <net/stack.h>

/** What NextSeg() chose, by the number of RFC 6675's rule. */
typedef enum
{
    TCP_NEXT_NONE   = 0,  ///< Nothing to send (rule 5).
    TCP_NEXT_LOST   = 1,  ///< A run deemed lost, sent again (rule 1).
    TCP_NEXT_NEW    = 2,  ///< Data never sent (rule 2): the caller sends it from HighData.
    TCP_NEXT_HOLE   = 3,  ///< A run below the highest one SACKed, not deemed lost yet (rule 3).
    TCP_NEXT_RESCUE = 4,  ///< The rescue retransmission, of the highest byte not SACKed (rule 4).
} tcp_next_rule;

/** Forgets every run, as after a retransmission timeout (RFC 2018, 8; RFC 6675, 5.1). */
void tcp_sack_clear(net_tcp_scoreboard *board);

/**
 * Update(): forgets what @p una acknowledges and adds the @p count blocks of an ACK, those parts of them between
 * @p una and @p high_data. When there is no room for a run, the highest is forgotten. Returns how many bytes no run
 * held before, which make the ACK a duplicate one in RFC 6675's sense when there are any.
 */
uint32_t tcp_sack_update(net_tcp_scoreboard *board, uint32_t una, uint32_t high_data, const net_tcp_range *blocks,
                         unsigned count);

/** Whether @p seq is SACKed. */
bool tcp_sack_holds(const net_tcp_scoreboard *board, uint32_t seq);

/** IsLost(): DupThresh runs SACKed above @p seq, or more than (DupThresh - 1) * @p mss bytes. */
bool tcp_sack_is_lost(const net_tcp_scoreboard *board, uint32_t seq, uint32_t mss);

/** SetPipe(): the bytes from @p una to @p high_data that are deemed in the network. */
uint32_t tcp_sack_pipe(const net_tcp_scoreboard *board, uint32_t una, uint32_t high_data, uint32_t high_rxt,
                       uint32_t mss);

/**
 * NextSeg(): the next segment to send in recovery, of up to @p mss bytes from @p *seq, @p *length long. @p new_data
 * tells whether data never sent may go, which the window and the program decide; @p rescue whether HighACK has passed
 * RescueRxt. A segment sent again never holds bytes the peer SACKed, and the rescue retransmission is only of bytes
 * past HighRxt, which were not sent again yet.
 */
tcp_next_rule tcp_sack_next(const net_tcp_scoreboard *board, uint32_t una, uint32_t high_data, uint32_t high_rxt,
                            uint32_t mss, bool new_data, bool rescue, uint32_t *seq, uint32_t *length);

/**
 * The first byte from @p seq on that is not SACKed; @p *limit is then the first SACKed byte after it, or
 * @p high_data. What a sender that goes back after a timeout sends again (RFC 6675, 5.1).
 */
uint32_t tcp_sack_unsacked(const net_tcp_scoreboard *board, uint32_t seq, uint32_t high_data, uint32_t *limit);

/** How many bytes before @p seq are SACKed. */
uint32_t tcp_sack_below(const net_tcp_scoreboard *board, uint32_t seq);

#endif  // DOS64_NET_CORE_TCP_SACK_H