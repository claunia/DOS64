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
 * @file visible.h
 * @brief BLUETOOTH VISIBLE (D387), as main.c calls it.
 */

#ifndef DOS64_APPS_BLUETOOTH_VISIBLE_H
#define DOS64_APPS_BLUETOOTH_VISIBLE_H

/**
 * Makes controller @p index visible for @p seconds and answers the pairings devices start until one is paired, the
 * time is over or Esc is pressed; 0 seconds ends it at once. The exit code.
 */
int bluetooth_visible(unsigned index, unsigned seconds);

#endif  // DOS64_APPS_BLUETOOTH_VISIBLE_H