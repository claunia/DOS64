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
 * @file panic.h
 * @brief Stopping the machine on a fatal error.
 */

#ifndef DOS64_KERNEL_CORE_PANIC_H
#define DOS64_KERNEL_CORE_PANIC_H

#include "arch/idt.h"

/** Stops the machine, showing the message, the registers at the call and a stack trace on screen and on COM1. */
_Noreturn void panic(const char *format, ...) __attribute__((format(printf, 1, 2)));

/** Stops the machine after an exception nobody handles, showing the registers saved in @p frame. */
_Noreturn void panic_exception(const interrupt_frame *frame);

#endif  // DOS64_KERNEL_CORE_PANIC_H