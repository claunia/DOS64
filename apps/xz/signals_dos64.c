// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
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
 * @file signals_dos64.c
 * @brief XZ Utils' signals.h on DOS64, whose Ctrl-C is a handler's call and no signal.
 *
 * The handler only asks xz to stop, which it does between blocks, deleting the file half written.
 */
#include "private.h"

volatile sig_atomic_t user_abort = false;

/** Set apart from user_abort, which xz also sets by itself. */
static volatile sig_atomic_t interrupted = false;

static int break_handler(void)
{
    interrupted = true;
    user_abort  = true;

    // Goes on, so that what is half written is deleted before the program ends.
    return 1;
}

extern void signals_init(void)
{
    (void)dos64_set_handler(DOS64_HANDLER_CTRL_C, (void *)break_handler);
}

extern void signals_exit(void)
{
    if(interrupted)
        set_exit_status(E_ERROR);
}