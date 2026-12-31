/*-
 * Copyright (c) 2026 Natalia Portillo
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR(S) ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE AUTHOR(S) BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
 * NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

/*
 * DOS64: what libarchive's DOS64 sections share. They call DOS64's API, as the
 * Windows ones call Win32's; files are open as DOS64's handles, which are what
 * libarchive's API calls file descriptors.
 */

#ifndef LIBARCHIVE_ARCHIVE_DOS64_H_INCLUDED
#define	LIBARCHIVE_ARCHIVE_DOS64_H_INCLUDED

#ifndef __LIBARCHIVE_BUILD
#error This header is only to be used internally to libarchive.
#endif

#include <errno.h>
#include <signal.h>	/* uid_t. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#include <dos64.h>
#include <dos64/stdio.h>

/* What archives hold as the numbers of Unix's devices, as archive.h gives it. */
typedef int64_t	dev_t;

/* DOS's attributes, which are also Windows' and archive formats': libarchive
 * gives the first three as file flags (rdonly, hidden, system). */
#define	FILE_ATTRIBUTE_READONLY		DOS64_ATTR_READ_ONLY
#define	FILE_ATTRIBUTE_HIDDEN		DOS64_ATTR_HIDDEN
#define	FILE_ATTRIBUTE_SYSTEM		DOS64_ATTR_SYSTEM
#define	FILE_ATTRIBUTE_DIRECTORY	DOS64_ATTR_DIRECTORY
#define	FILE_ATTRIBUTE_ARCHIVE		DOS64_ATTR_ARCHIVE

/* Converts between DOS's local times and time_t. */
time_t	 __la_dos64_time(const dos64_time *time);
void	 __la_dos64_to_time(time_t t, dos64_time *time);
/* The time_t of a date and time in UTC, whose fields are in their ranges.
 * mktime() cannot tell: in the hour that summer time skips it gives another. */
time_t	 __la_dos64_timegm(const struct tm *tm);

/* Sets errno from a DOS64 error code and gives -1. */
int	 __la_dos64_error(int64_t result);
/* A call's result as it is, or -1, with errno set, when it failed. */
int64_t	 __la_dos64_result(int64_t result);
/* The same for a write of some bytes: a full disk takes none of them, and
 * says so with 0. */
ssize_t	 __la_dos64_written(int64_t result, size_t bytes);
/* Whether what a handle has open is a file, and not a device. */
int	 __la_dos64_is_file(const dos64_file_info *info);

/* Creates a temporary file, and gives its handle and its name, or -1 with
 * errno set. DOS deletes no open file, so its name stays until it is closed
 * by the second, which deletes it. */
int	 __la_dos64_open_temp(char **path);
void	 __la_dos64_close_temp(int handle, char *path);

#endif /* !LIBARCHIVE_ARCHIVE_DOS64_H_INCLUDED */