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
 * @file break.c
 * @brief Ctrl-C and Ctrl-Break, and the BREAK setting.
 *
 * As on DOS, a break is noticed at syscalls: after the console ones always, and after every one with BREAK=ON. It
 * shows ^C on standard output and calls the program's Ctrl-C handler, which returns non-zero to go on; without one,
 * the program ends, and its parent learns it ended by Ctrl-C.
 */

#include "proc/break.h"
#include "console/con.h"
#include "console/keyboard.h"
#include "core/syscall.h"
#include "proc/callback.h"
#include "proc/files.h"
#include "proc/hooks.h"
#include "proc/process.h"

static bool checking;  ///< BREAK=ON.

void break_take(bool shown)
{
    process *p = process_current();

    if(!p) return;

    // Ctrl+Break stops a debugged program for its debugger, as its system call returns, rather than ending it.
    if(p->context.debug && keyboard_break_key_pending()) return;

    // A TSR's Ctrl-C hook may take the break for itself.
    if(hooks_ctrl_c()) return;

    if(!shown) files_write(DOS64_STDOUT, "^C\r\n", 4);

    if(p->ctrl_c_handler)
    {
        bool    returned;
        int64_t go_on = callback_call(p, p->ctrl_c_handler, 0, 0, 0, 0, &returned);

        if(returned && go_on) return;
    }

    user_end(USER_BREAK, 0);
}

static void after(syscall_frame *frame, uint64_t number)
{
    (void)frame;

    process *p = process_current();

    if(!p || p->in_callback) return;

    // With BREAK=OFF only the console calls check, and a break CON input already saw.
    if(!checking && DOS64_SYSCALL_GROUP(number) != DOS64_SYSCALL_GROUP(DOS64_SYS_CONSOLE_READ) && !con_break_pending())
        return;

    if(con_check_break()) break_take(false);
}

static int64_t sys_break(syscall_frame *frame)
{
    int64_t wanted = (int64_t)SYSCALL_ARG0(frame);
    bool    was    = checking;

    if(wanted >= 0) checking = wanted != 0;

    return was;
}

void break_set(bool on) { checking = on; }

bool break_is_on(void) { return checking; }

void break_init(void)
{
    syscall_after = after;
    syscall_register(DOS64_SYS_BREAK, sys_break);
}