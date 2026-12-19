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
 * @file rexxdump.h
 * @brief REXXDUMP, PC-DOS 7's tool that lists a REXX program's variables, run inside REXX (D225).
 */

#ifndef DOS64_REXX_REXXDUMP_H
#define DOS64_REXX_REXXDUMP_H

/** Whether a command is REXXDUMP, which REXX runs itself rather than through COMMAND.COM. */
int dos64_rexx_is_dump(const streng *command);

/** Lists the variables of the current procedure on standard output, as PC-DOS 7's REXXDUMP did. */
void dos64_rexx_dump(tsd_t *TSD);

#endif  // DOS64_REXX_REXXDUMP_H