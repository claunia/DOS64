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
 * @file tcp_sack.c
 * @brief TCP's scoreboard (RFC 6675): Update(), IsLost(), SetPipe() and NextSeg() over runs of sequence numbers.
 *
 * The scoreboard keeps runs, as RFC 6675, section 3, suggests, rather than a mark for each byte. Between two runs
 * there is a hole whose bytes all have the same runs above them, so IsLost() is the same for all of them, and SetPipe()
 * and NextSeg() go from hole to hole. The tail after the highest run is a hole that is never lost.
 */

#include <net/stack.h>

#include "tcp_sack.h"

static bool seq_lt(uint32_t a, uint32_t b) { return (int32_t)(a - b) < 0; }

static bool seq_le(uint32_t a, uint32_t b) { return (int32_t)(a - b) <= 0; }

static bool seq_gt(uint32_t a, uint32_t b) { return (int32_t)(a - b) > 0; }

static uint32_t seq_max(uint32_t a, uint32_t b) { return seq_gt(a, b) ? a : b; }

static uint32_t seq_min(uint32_t a, uint32_t b) { return seq_lt(a, b) ? a : b; }

/** How many bytes from @p start to @p end no run holds. */
static uint32_t uncovered(const net_tcp_scoreboard *b, uint32_t start, uint32_t end)
{
    uint32_t bytes = end - start;

    for(unsigned i = 0; i < b->count; i++)
    {
        uint32_t from = seq_max(start, b->run[i].start), to = seq_min(end, b->run[i].end);

        if(seq_lt(from, to)) bytes -= to - from;
    }

    return bytes;
}

void tcp_sack_clear(net_tcp_scoreboard *board) { board->count = 0; }

/** Adds a run, joined with those it overlaps or touches; the highest goes when there is no room. */
static void insert(net_tcp_scoreboard *b, uint32_t start, uint32_t end)
{
    unsigned at = 0;

    // The first run that ends at or after the start: it, and those after it that start by the end, are joined.
    while(at < b->count && seq_lt(b->run[at].end, start)) at++;

    unsigned last = at;

    while(last < b->count && seq_le(b->run[last].start, end))
    {
        start = seq_min(start, b->run[last].start);
        end   = seq_max(end, b->run[last].end);
        last++;
    }

    unsigned joined = last - at;

    if(joined == 0)
    {
        if(b->count == NET_TCP_SACKED)
        {
            // Full: the highest run goes, or this one if it is the highest.
            if(at == b->count) return;

            b->count--;
        }

        for(unsigned k = b->count; k > at; k--) b->run[k] = b->run[k - 1];

        b->count++;
    }
    else
    {
        for(unsigned k = at + 1; k + joined - 1 < b->count; k++) b->run[k] = b->run[k + joined - 1];

        b->count = (uint8_t)(b->count - (joined - 1));
    }

    b->run[at].start = start;
    b->run[at].end   = end;
}

uint32_t tcp_sack_update(net_tcp_scoreboard *board, uint32_t una, uint32_t high_data, const net_tcp_range *blocks,
                         unsigned count)
{
    // What the cumulative ACK covers is no longer the scoreboard's.
    unsigned gone = 0;

    while(gone < board->count && seq_le(board->run[gone].end, una)) gone++;

    for(unsigned k = gone; k < board->count; k++) board->run[k - gone] = board->run[k];

    board->count = (uint8_t)(board->count - gone);

    if(board->count && seq_lt(board->run[0].start, una)) board->run[0].start = una;

    uint32_t newly = 0;

    // A block below the cumulative ACK (a D-SACK, RFC 2883) or past what was sent tells nothing of the holes.
    for(unsigned i = 0; i < count; i++)
    {
        uint32_t start = seq_max(blocks[i].start, una), end = seq_min(blocks[i].end, high_data);

        if(seq_lt(blocks[i].start, blocks[i].end) && seq_lt(start, end))
        {
            newly += uncovered(board, start, end);
            insert(board, start, end);
        }
    }

    return newly;
}

bool tcp_sack_holds(const net_tcp_scoreboard *board, uint32_t seq)
{
    for(unsigned i = 0; i < board->count; i++)
        if(seq_le(board->run[i].start, seq) && seq_lt(seq, board->run[i].end)) return true;

    return false;
}

bool tcp_sack_is_lost(const net_tcp_scoreboard *board, uint32_t seq, uint32_t mss)
{
    uint32_t runs = 0, bytes = 0;

    for(unsigned i = 0; i < board->count; i++)
    {
        if(seq_le(board->run[i].end, seq)) continue;

        runs++;
        bytes += board->run[i].end - seq_max(board->run[i].start, seq + 1);
    }

    return runs >= NET_TCP_DUPTHRESH || bytes > (NET_TCP_DUPTHRESH - 1) * mss;
}

uint32_t tcp_sack_pipe(const net_tcp_scoreboard *board, uint32_t una, uint32_t high_data, uint32_t high_rxt,
                       uint32_t mss)
{
    uint32_t pipe = 0, at = una;

    for(unsigned i = 0; i <= board->count; i++)
    {
        uint32_t end = i < board->count ? board->run[i].start : high_data;

        if(seq_lt(at, end))
        {
            // (a) What is not deemed lost is on its way; (b) what was sent again is too.
            if(!tcp_sack_is_lost(board, at, mss)) pipe += end - at;

            if(seq_lt(at, high_rxt)) pipe += seq_min(end, high_rxt) - at;
        }

        if(i < board->count) at = seq_max(at, board->run[i].end);
    }

    return pipe;
}

tcp_next_rule tcp_sack_next(const net_tcp_scoreboard *board, uint32_t una, uint32_t high_data, uint32_t high_rxt,
                            uint32_t mss, bool new_data, bool rescue, uint32_t *seq, uint32_t *length)
{
    // Rules 1 and 3 look at the holes below the highest run, from HighRxt on: the lowest lost one, or else the lowest.
    for(int pass = 0; pass < 2; pass++)
    {
        uint32_t at = una;

        for(unsigned i = 0; i < board->count; i++)
        {
            uint32_t from = seq_max(at, high_rxt), end = board->run[i].start;

            if(seq_lt(from, end) && (pass == 1 || tcp_sack_is_lost(board, from, mss)))
            {
                *seq    = from;
                *length = end - from < mss ? end - from : mss;
                return pass == 0 ? TCP_NEXT_LOST : TCP_NEXT_HOLE;
            }

            at = seq_max(at, board->run[i].end);
        }

        // Rule 2, between them.
        if(pass == 0 && new_data)
        {
            *seq    = high_data;
            *length = mss;
            return TCP_NEXT_NEW;
        }
    }

    // Rule 4: once a recovery, the segment that ends with the highest byte not SACKed. Below the highest run, rule 3
    // has sent every hole again by now, so that byte is in the tail past it; what was sent again in this recovery is
    // not sent a third time.
    if(rescue)
    {
        uint32_t start = board->count ? seq_max(board->run[board->count - 1].end, una) : una, end = high_data;

        if(seq_lt(start, end) && seq_gt(end, high_rxt))
        {
            *seq    = end - start > mss ? end - mss : start;
            *length = end - *seq;
            return TCP_NEXT_RESCUE;
        }
    }

    return TCP_NEXT_NONE;
}

uint32_t tcp_sack_unsacked(const net_tcp_scoreboard *board, uint32_t seq, uint32_t high_data, uint32_t *limit)
{
    *limit = high_data;

    for(unsigned i = 0; i < board->count; i++)
    {
        if(seq_le(board->run[i].end, seq)) continue;

        if(seq_le(board->run[i].start, seq))
        {
            seq = board->run[i].end;
            continue;
        }

        *limit = board->run[i].start;
        break;
    }

    return seq;
}

uint32_t tcp_sack_below(const net_tcp_scoreboard *board, uint32_t seq)
{
    uint32_t bytes = 0;

    for(unsigned i = 0; i < board->count && seq_lt(board->run[i].start, seq); i++)
        bytes += seq_min(board->run[i].end, seq) - board->run[i].start;

    return bytes;
}