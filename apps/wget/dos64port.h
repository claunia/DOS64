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
 * @file dos64port.h
 * @brief WGET.EXE's port to DOS64: what DOS64's sections of Wget's sources share, as mswindows.h is Windows'.
 *
 * Included by Wget's sysdep.h. Wget's files are DOS64's handles and DOS64's details of a file, its connections
 * DOS64's sockets, and what the port adds is in apps/wget/dos64.c.
 */

#ifndef DOS64_WGET_PORT_H
#define DOS64_WGET_PORT_H

#include <dos64/dos64.h>
#include <dos64/stdio.h>

#include <stdbool.h>
#include <stdio.h>
#include <time.h>

#define PATH_SEPARATOR '\\'

/** A file's size and position, as Wget counts them. */
typedef long long off_t;

/** The local time of a DOS64 file's details, as seconds since the epoch, in the zone. */
time_t dos64_wget_time(const dos64_time *time);

/** Seconds since the epoch as a DOS64 local time, in the zone. */
dos64_time dos64_wget_local(time_t seconds);

/**
 * True when @p name matches @p pattern with DOS's wildcards, without regard to case, as dos64_match_name() matches
 * them; with @p pathname, part by part, '/' or '\\' separating the parts, so that '*' takes no separator.
 */
bool dos64_wget_match(const char *pattern, const char *name, bool pathname);

/** The details of @p name, as dos64_get_info() gives them: true when it exists. */
bool dos64_wget_info(const char *name, dos64_file_info *info);

/** True when the details are of a regular file: not a directory, a volume label or a device. */
bool dos64_wget_regular(const dos64_file_info *info);

/** True when the details are of a directory. */
bool dos64_wget_directory_p(const dos64_file_info *info);

/** The directory WGET.EXE is in, Wget's home on DOS64 and where wget.ini is; malloc'd. */
char *dos64_wget_directory(void);

/** Keeps @p name, a temporary file, to delete once it is closed: an open file cannot be deleted (D261). */
void dos64_wget_temporary(const char *name);

/** Deletes the temporary files kept, those closed; the others at exit. */
void dos64_wget_temporaries_delete(void);

/** A broken-down UTC time as seconds since the epoch, as C23's timegm() gives it. */
time_t dos64_wget_utc(const struct tm *fields);

/** A line typed at the console without showing it, for --ask-password; malloc'd. */
char *dos64_wget_password(void);

/**
 * --use-askpass: runs @p program with @p question through COMMAND.COM, its output redirected to a temporary file,
 * and gives the answer's first line, malloc'd; NULL with errno set when it gave none.
 */
char *dos64_wget_ask(const char *program, const char *question);

#endif  // DOS64_WGET_PORT_H