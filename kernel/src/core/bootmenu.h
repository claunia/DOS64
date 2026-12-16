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
 * @file bootmenu.h
 * @brief The CONFIG.SYS start-up menu, as MS-DOS 6 showed it.
 *
 * startup_config() calls it when CONFIG.SYS has a [MENU] block.
 */

#ifndef DOS64_KERNEL_CORE_BOOTMENU_H
#define DOS64_KERNEL_CORE_BOOTMENU_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Shows the [MENU] block of CONFIG.SYS and lets the user choose, following SUBMENUs, until an item that names a block
 * is chosen: its name goes to @p chosen (@p size bytes). With @p keys, F5 bypasses CONFIG.SYS, leaving @p chosen empty,
 * and F8 asks for each line, either setting @p *start (DOS64_START_*). False when the text has no [MENU] block.
 */
bool bootmenu_choose(const char *text, size_t length, char *chosen, size_t size, bool keys, int *start);

#endif  // DOS64_KERNEL_CORE_BOOTMENU_H