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
 * @file step.c
 * @brief DEBUG's source stepping (D379): .S [n], .N [n] and .O, and the source line where the program stops.
 *
 * A step by line runs the program an instruction at a time until it reaches the start of a statement of another line,
 * as the line table marks it; staying on the line, or landing in its middle, goes on. A call is stepped over by
 * running to its return address, with the stack pointer back where it was before the call, so that a recursive call
 * reaching the same address does not stop it. .S steps into a call whose code has a line, and stops after the
 * callee's prologue, where its body starts; a callee without debugging information, the C library's or a DLL's, is
 * stepped over. .N steps over the calls inlined into the line too, as if they were calls, and both stop when the
 * function returns to its caller, in the middle of the caller's line. .O steps until the function returns, over its
 * calls, or until the program leaves an inlined call's code. A breakpoint, a watchpoint, Ctrl+Break or the program's
 * end stop a step, as they stop G.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "control.h"
#include "srcpos.h"
#include "step.h"
#include "x86.h"

#define MAX_REPEAT 0x10000

// ----- Running

/** The instruction at RIP. */
static bool next_instruction(x86_instruction *in)
{
    uint8_t  code[X86_MAX_LENGTH];
    uint64_t rip = ctl_registers()->rip;
    size_t   n   = ctl_read(rip, code, sizeof(code));

    if(!n) return false;

    x86_decode(code, n, rip, 64, in);
    return true;
}

/** Runs to @p address with the stack pointer at @p rsp or above it: the return of a call that started there. */
static ctl_result run_to_return(uint64_t address, uint64_t rsp)
{
    for(;;)
    {
        ctl_result result = ctl_run(false, &address, 1);

        if(result != CTL_STOPPED) return result;

        const dos64_debug_registers *r = ctl_registers();

        if(r->rip == address && r->rsp >= rsp) return CTL_STOPPED;
    }
}

/**
 * Runs one instruction, stepping over a call; *returned says that a return of the function ran. With @p into, a call
 * to code that has a line is stepped into, and *entered says so.
 */
static ctl_result one_instruction(bool into, bool *returned, bool *entered)
{
    x86_instruction in;

    *returned = *entered = false;

    if(!next_instruction(&in)) return ctl_run(true, NULL, 0);

    if(in.flow == X86_FLOW_CALL)
    {
        const dos64_debug_registers *r     = ctl_registers();
        uint64_t                     after = r->rip + in.length, rsp = r->rsp;

        if(into)
        {
            ctl_result result = ctl_run(true, NULL, 0);

            if(result != CTL_STOPPED) return result;

            src_position callee;

            src_position_of(ctl_session(), ctl_registers()->rip, &callee);

            if(callee.has_line)
            {
                *entered = true;
                return CTL_STOPPED;
            }
        }

        return run_to_return(after, rsp);
    }

    ctl_result result = ctl_run(true, NULL, 0);

    *returned = in.flow == X86_FLOW_RETURN && result == CTL_STOPPED;
    return result;
}

/** One line: .S with @p into, .N without. */
static ctl_result step_line(bool into)
{
    const src_session *session = ctl_session();
    src_position       start;

    src_position_of(session, ctl_registers()->rip, &start);

    for(;;)
    {
        bool       returned, entered;
        ctl_result result = one_instruction(into, &returned, &entered);

        if(result != CTL_STOPPED) return result;

        uint64_t     rip = ctl_registers()->rip;
        src_position here;

        src_position_of(session, rip, &here);

        // Into a function that has lines: to the end of its prologue.
        if(entered)
        {
            if(here.function && !here.function->inlined)
            {
                uint64_t body = dbg_function_body(&here.image->info, here.function) + here.image->bias;

                if(body != rip && dbg_function_holds(&here.image->info, here.function, body - here.image->bias))
                    return ctl_run(false, &body, 1);
            }

            return CTL_STOPPED;
        }

        // Back in the caller: there, in the middle of its line, unless it has none.
        if(returned)
        {
            if(here.has_line) return CTL_STOPPED;

            continue;
        }

        // .N steps over the calls inlined into its line.
        if(!into && here.image == start.image && start.function &&
           src_inlined_into(&here.image->info, here.function, start.function))
            continue;

        // From code of no line, the first statement reached.
        if(src_stops_at(&start, rip, &here)) return CTL_STOPPED;
    }
}

/** .O: to the caller, or out of the inlined call. */
static ctl_result step_out(void)
{
    const src_session *session = ctl_session();
    src_position       start;

    src_position_of(session, ctl_registers()->rip, &start);

    for(;;)
    {
        bool       returned, entered;
        ctl_result result = one_instruction(false, &returned, &entered);

        if(result != CTL_STOPPED) return result;

        if(start.function && start.function->inlined)
        {
            uint64_t rip = ctl_registers()->rip;

            if(src_image_at(session, rip) != start.image ||
               !dbg_function_holds(&start.image->info, start.function, rip - start.image->bias))
                return CTL_STOPPED;

            continue;
        }

        if(returned) return CTL_STOPPED;
    }
}

bool step_command(const char *line)
{
    const char *p = line;

    while(*p == ' ' || *p == '\t') p++;

    if(*p != '.') return false;

    char letter = (char)toupper((unsigned char)p[1]);

    if(!letter || isalpha((unsigned char)p[2]) || !strchr("SNO", letter)) return false;

    p += 2;

    while(*p == ' ' || *p == '\t') p++;

    // A count, as C writes it, for .S and .N.
    uint64_t times = 1;

    if(*p)
    {
        char *end;

        if(letter == 'O' || !isdigit((unsigned char)*p)) return false;

        times = strtoull(p, &end, 0);

        while(*end == ' ' || *end == '\t') end++;

        if(*end || !times || times > MAX_REPEAT) return false;
    }

    for(uint64_t i = 0; i < times; i++)
    {
        ctl_result result = letter == 'O' ? step_out() : step_line(letter == 'S');

        if(result == CTL_GONE) return true;

        src_show(ctl_session(), ctl_registers()->rip, stdout);
        ctl_stopped();

        if(result == CTL_SHOWN) break;
    }

    return true;
}