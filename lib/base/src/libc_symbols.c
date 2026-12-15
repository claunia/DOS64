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
 * @file libc_symbols.c
 * @brief C library memory functions for freestanding target builds.
 *
 * The compiler may emit calls to memcpy, memmove, memset and memcmp for structure copies and initialisation, so
 * freestanding target images need these symbols. Host builds use the host C library instead.
 */

#include <base/string.h>

void *memcpy(void *restrict dst, const void *restrict src, size_t n) { return base_memcpy(dst, src, n); }

void *memmove(void *dst, const void *src, size_t n) { return base_memmove(dst, src, n); }

void *memset(void *dst, int c, size_t n) { return base_memset(dst, c, n); }

int memcmp(const void *a, const void *b, size_t n) { return base_memcmp(a, b, n); }