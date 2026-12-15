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
 * @file syscall.c
 * @brief The syscall table.
 *
 * Until the table is filled in, only ending the program is known; every other function answers "invalid function".
 */

#include "arch/user.h"

#define SYS_EXIT 0x0001

/// DOS error 1, invalid function, negated as syscalls return errors.
#define ERROR_INVALID_FUNCTION 1

void syscall_dispatch(syscall_frame *frame)
{
    switch(frame->rax)
    {
        case SYS_EXIT:
            user_exit(frame->rdi);
        default:
            frame->rax = (uint64_t)-ERROR_INVALID_FUNCTION;
            break;
    }
}