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
 * @brief GNU make's configuration for DOS64.
 *
 * What configure finds on other systems, written for DOS64's SDK: ISO C and DOS64's API, DOS's paths, and commands
 * run one at a time, as on DJGPP. Archive members, the jobserver and output synchronisation, which need concurrent
 * processes or POSIX's archives, are left out.
 */

#ifndef DOS64_MAKE_CONFIG_H
#define DOS64_MAKE_CONFIG_H

#include "mkconfig.h"

#define MAKE_HOST "x86_64-pc-dos64"

/* DOS's file times are not finer than a second, and FAT's not finer than two. */
#define FILE_TIMESTAMP_HI_RES 0

#define HAVE_DOS_PATHS 1

/* DOS's file systems compare names without regard to case. */
#define HAVE_CASE_INSENSITIVE_FS 1
#define NO_ARCHIVES              1
#define NO_OUTPUT_SYNC           1

#define STDC_HEADERS    1
#define HAVE_INTTYPES_H 1
#define HAVE_LIMITS_H   1
#define HAVE_LOCALE_H   1
#define HAVE_STDINT_H   1
#define HAVE_STDLIB_H   1
#define HAVE_STRING_H   1
#define HAVE_ATEXIT     1
#define HAVE_SETVBUF    1
#define HAVE_STRCOLL    1
#define HAVE_STRERROR   1
#define HAVE_STRTOLL    1

/* Case-insensitive comparison is DOS64's. */
#define HAVE_STRICMP  1
#define HAVE_STRNICMP 1
#define stricmp       dos64_stricmp
#define strnicmp      dos64_strnicmp

#define SCCS_GET "get"

/* Where -lNAME prerequisites are looked for besides VPATH: the self-hosted SDK's libraries (D116). */
#define LIBDIR "/DEV/LIB"

/* Make's messages are not translated: the C library has no gettext. */
#define LOCALEDIR ""

#include "dos64make.h"
#include "mkcustom.h"

#endif