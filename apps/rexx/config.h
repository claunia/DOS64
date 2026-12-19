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
 * @brief Regina's configuration on DOS64, in place of what its configure script writes: ISO C's headers and functions,
 * and the few of POSIX's that DOS64's layer gives (D220).
 */

#ifndef DOS64_REXX_CONFIG_H
#define DOS64_REXX_CONFIG_H

#define STDC_HEADERS  1
#define HAVE_ASSERT_H 1
#define HAVE_CTYPE_H  1
#define HAVE_ERRNO_H  1
#define HAVE_LIMITS_H 1
#define HAVE_MATH_H   1
#define HAVE_SETJMP_H 1
#define HAVE_SIGNAL_H 1
#define HAVE_STDARG_H 1
#define HAVE_STDIO_H  1
#define HAVE_STDLIB_H 1
#define HAVE_STDINT_H 1
#define HAVE_STRING_H 1
#define HAVE_TIME_H   1
#define HAVE_MEMCPY   1
#define HAVE_MEMMOVE  1
#define HAVE_STRERROR 1
#define HAVE_VSPRINTF 1
#define HAVE_DIV      1
#define HAVE_RAISE    1

// What DOS64's layer gives.
#define HAVE_UNISTD_H     1
#define HAVE_SYS_STAT_H   1
#define HAVE_FCNTL_H      1
#define HAVE_SYS_SOCKET_H 1
#define HAVE_NETINET_IN_H 1
#define HAVE_NETDB_H      1
#define HAVE_ARPA_INET_H  1
#define HAVE_PUTENV       1
#define HAVE_FTRUNCATE    1
#define HAVE_USLEEP       1
#define HAVE__FULLPATH    1

#endif  // DOS64_REXX_CONFIG_H