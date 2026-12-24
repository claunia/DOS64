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
 * @file bp.h
 * @brief DEBUG's breakpoints (D379): .BP, .BL, .BC, .BD and .BE.
 *
 * A breakpoint is kept as it was written, a function's name, a file:line or an address, and found again in the
 * program's images each time they change: when a program is loaded, its DLLs with it. One whose place is in no image
 * loaded waits, pending, until one has it. A name gives the end of the function's prologue and every place it was
 * inlined at; a line, each run of code it has (a line inlined into several functions has one in each). Its hits are
 * counted when its condition holds, and it stops the program once they reach the count HITS asks, 1 by default.
 * Commands write to a stream, so the tests read what they print.
 */

#ifndef DOS64_DEBUG_BP_H
#define DOS64_DEBUG_BP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "source.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define BP_MAX            32
#define BP_PLACES         8
#define BP_PLACE_SIZE     128
#define BP_CONDITION_SIZE 256

    typedef struct
    {
        unsigned number;  ///< 0 for a free entry.
        char     place[BP_PLACE_SIZE];
        char     condition[BP_CONDITION_SIZE];  ///< "" for none.
        uint64_t wanted;                        ///< The hit it stops at, and every one after it.
        uint64_t hits;
        bool     enabled;
        size_t   address_count;  ///< 0 while pending.
        uint64_t addresses[BP_PLACES];
    } breakpoint;

    typedef struct
    {
        breakpoint list[BP_MAX];
        unsigned   next;  ///< The number the next breakpoint gets, from 1.
    } bp_table;

    /** What a breakpoint the program reached says. */
    typedef enum
    {
        BP_NOT_ONE,  ///< No enabled breakpoint is at the address.
        BP_GO_ON,    ///< Its condition is false, or its hits have not reached the count: the program runs on.
        BP_STOP,     ///< The program stops.
    } bp_decision;

    /**
     * Runs the breakpoint command @p line (".BP", ".BL", ".BC", ".BD", ".BE"), writing to @p out. False when it is no
     * such command or its parameters are wrong.
     */
    bool bp_command(bp_table *table, const src_session *session, const char *line, FILE *out);

    /** Finds every breakpoint's places again in @p session's images, as a program was loaded. */
    void bp_resolve(bp_table *table, const src_session *session);

    /** The addresses of the enabled breakpoints, up to @p max in @p out, each once; how many there are. */
    size_t bp_addresses(const bp_table *table, uint64_t *out, size_t max);

    /** The enabled breakpoint at @p address, or NULL. */
    breakpoint *bp_at(bp_table *table, uint64_t address);

    /**
     * Evaluates a breakpoint's condition @p text where the program stopped: *@p truth is whether it holds. False when
     * it cannot be evaluated, with why in @p error, of @p error_size bytes.
     */
    typedef bool (*bp_truth)(void *user, const char *text, bool *truth, char *error, size_t error_size);

    /**
     * The program reached @p address: counts a hit of the breakpoint there when its condition holds, as @p truth
     * evaluates it with @p user, and says whether it stops. A condition that cannot be evaluated stops it, saying why;
     * a stop says which breakpoint on @p out.
     */
    bp_decision bp_hit(bp_table *table, uint64_t address, bp_truth truth, void *user, FILE *out);

#ifdef __cplusplus
}
#endif

#endif