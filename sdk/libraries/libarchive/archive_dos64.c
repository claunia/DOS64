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
 * DOS64: errors, times and temporary files, for libarchive's DOS64 sections.
 */

#include "archive_platform.h"

#if defined(__DOS64__)

#include <stdlib.h>
#include <string.h>

#include "archive.h"
#include "archive_private.h"
#include "archive_random_private.h"
#include "archive_string.h"

/* What dos64_handle_info() gives as a device's drive. */
#define	NO_DRIVE	0xFF

int
__la_dos64_error(int64_t result)
{
	errno = dos64_to_errno(result);
	return (-1);
}

int64_t
__la_dos64_result(int64_t result)
{
	return (result < 0 ? __la_dos64_error(result) : result);
}

ssize_t
__la_dos64_written(int64_t result, size_t bytes)
{
	if (result == 0 && bytes > 0)
		result = -DOS64_E_DISK_FULL;
	return ((ssize_t)__la_dos64_result(result));
}

int
__la_dos64_is_file(const dos64_file_info *info)
{
	return (info->drive != NO_DRIVE);
}

time_t
__la_dos64_time(const dos64_time *time)
{
	struct tm tm;

	if (time->year == 0)
		return (0);
	memset(&tm, 0, sizeof(tm));
	tm.tm_year = time->year - 1900;
	tm.tm_mon = time->month - 1;
	tm.tm_mday = time->day;
	tm.tm_hour = time->hour;
	tm.tm_min = time->minute;
	tm.tm_sec = time->second;
	tm.tm_isdst = -1;
	return (mktime(&tm));
}

time_t
__la_dos64_timegm(const struct tm *tm)
{
	static const int before[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243,
	    273, 304, 334 };
	int64_t year = (int64_t)tm->tm_year + 1900, days;

	/* The leap days before this year, and this year's once it passed. */
	if (tm->tm_mon < 2)
		year--;
	days = year / 4 - year / 100 + year / 400 - 477;
	days += ((int64_t)tm->tm_year - 70) * 365 + before[tm->tm_mon] +
	    tm->tm_mday - 1;
	return ((time_t)(days * 86400 + tm->tm_hour * 3600 + tm->tm_min * 60 +
	    tm->tm_sec));
}

void
__la_dos64_to_time(time_t t, dos64_time *time)
{
	struct tm tm;

	memset(time, 0, sizeof(*time));
	if (localtime_r(&t, &tm) == NULL)
		return;
	time->year = (uint16_t)(tm.tm_year + 1900);
	time->month = (uint8_t)(tm.tm_mon + 1);
	time->day = (uint8_t)tm.tm_mday;
	time->hour = (uint8_t)tm.tm_hour;
	time->minute = (uint8_t)tm.tm_min;
	time->second = (uint8_t)tm.tm_sec;
}

/* The directory of temporary files, with its final '\\': DOS's TEMP or TMP, or
 * else the current one, as DOS programs do. */
int
__archive_get_tempdir(struct archive_string *temppath)
{
	const char *directory = getenv("TEMP");
	char last;

	if (directory == NULL || *directory == '\0')
		directory = getenv("TMP");
	if (directory == NULL || *directory == '\0')
		directory = ".";
	archive_strcpy(temppath, directory);
	last = temppath->s[temppath->length - 1];
	if (last != '\\' && last != '/' && last != ':')
		archive_strappend_char(temppath, '\\');
	return (ARCHIVE_OK);
}

int
__la_dos64_open_temp(char **path)
{
	static const char digits[] = "0123456789ABCDEFGHIJKLMNOPQRSTUV";
	struct archive_string name;
	unsigned char random[6];
	int64_t handle;
	size_t i, directory;

	*path = NULL;
	archive_string_init(&name);
	__archive_get_tempdir(&name);
	directory = archive_strlen(&name);
	do {
		if (archive_random(random, sizeof(random)) != ARCHIVE_OK) {
			archive_string_free(&name);
			errno = EIO;
			return (-1);
		}
		name.length = directory;
		archive_strcat(&name, "LA");
		for (i = 0; i < sizeof(random); i++)
			archive_strappend_char(&name, digits[random[i] % 32]);
		archive_strcat(&name, ".TMP");
		handle = dos64_open(name.s, DOS64_OPEN_READ_WRITE |
		    DOS64_OPEN_CREATE | DOS64_OPEN_EXCLUSIVE |
		    DOS64_OPEN_NO_INHERIT, 0);
	} while (handle == -DOS64_E_FILE_EXISTS);
	if (handle >= 0) {
		/* Its full name, as the program may change directory. */
		char full[768];

		*path = strdup(dos64_truename(name.s, full, sizeof(full)) < 0 ?
		    name.s : full);
		if (*path == NULL) {
			dos64_close(handle);
			dos64_delete(name.s);
			handle = -DOS64_E_NO_MEMORY;
		}
	}
	archive_string_free(&name);
	return ((int)__la_dos64_result(handle));
}

void
__la_dos64_close_temp(int handle, char *path)
{
	if (handle < 0)
		return;
	dos64_close(handle);
	dos64_delete(path);
	free(path);
}

#endif /* __DOS64__ */