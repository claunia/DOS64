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
 * @file random.h
 * @brief Random bytes for RANDOM$ and the programs that read it.
 */

#ifndef DOS64_KERNEL_DEV_RANDOM_H
#define DOS64_KERNEL_DEV_RANDOM_H

#include <stddef.h>

/** Fills @p buffer with @p length random bytes. */
void random_bytes(void *buffer, size_t length);

/** Mixes @p length bytes into the generator's state, as writing to RANDOM$ does. */
void random_stir(const void *buffer, size_t length);

#endif  // DOS64_KERNEL_DEV_RANDOM_H