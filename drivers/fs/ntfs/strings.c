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
 * @file strings.c
 * @brief The C library's string functions the NTFS reader calls, for NTFS.IFS, which links no C library.
 *
 * Drivers have no C library: the kernel exports memcpy, memmove, memset and memcmp to them, and lib/base, built into
 * the driver, has the rest under its own names. The reader calls these three by the C library's names, as Linux's
 * code does; the host's unit tests take the C library's.
 */

#include <stddef.h>

#include <base/string.h>

size_t strlen(const char *s) { return base_strlen(s); }

int strcmp(const char *a, const char *b) { return base_strcmp(a, b); }

int strncmp(const char *a, const char *b, size_t n) { return base_strncmp(a, b, n); }