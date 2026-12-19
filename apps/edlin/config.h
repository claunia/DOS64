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
 * @file config.h
 * @brief FreeDOS EDLIN's configuration for the DOS64 SDK, in place of the one Autoconf made: ISO C's library, with
 * DOS64's calls where EDLIN needs more.
 */

#ifndef DOS64_EDLIN_CONFIG_H
#define DOS64_EDLIN_CONFIG_H

#define STDC_HEADERS    1
#define HAVE_STDIO_H    1
#define HAVE_STDLIB_H   1
#define HAVE_STRING_H   1
#define HAVE_STDINT_H   1
#define HAVE_INTTYPES_H 1
#define HAVE_MALLOC     1
#define HAVE_REALLOC    1
#define HAVE_MEMCHR     1
#define HAVE_MEMMOVE    1
#define HAVE_MEMSET     1
#define HAVE_STRCHR     1
#define HAVE_STRPBRK    1
#define HAVE_STRRCHR    1
#define HAVE_RENAME     1
#define HAVE_DOS64      1  ///< DOS64's calls: file attributes, console input.

#define PACKAGE         "edlin"
#define PACKAGE_NAME    "edlin"
#define PACKAGE_VERSION "2.24"
#define PACKAGE_STRING  "edlin 2.24"
#define VERSION         "2.24"

#endif  // DOS64_EDLIN_CONFIG_H