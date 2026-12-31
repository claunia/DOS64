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
 * DOS64: a program runs to its end, so no external program can be a
 * filter that data streams through. The program filters and the filters that
 * fall back to a program say so.
 */

#include "archive_platform.h"

#if defined(__DOS64__)

#include <stdlib.h>

#include "archive.h"
#include "archive_private.h"
#include "archive_read_private.h"
#include "archive_write_private.h"

static const char no_programs[] =
    "External programs cannot filter data on DOS64";

int
archive_read_support_filter_program(struct archive *a, const char *cmd)
{
	(void)cmd;
	archive_set_error(a, ARCHIVE_ERRNO_MISC, "%s", no_programs);
	return (ARCHIVE_FATAL);
}

int
archive_read_support_filter_program_signature(struct archive *a,
    const char *cmd, const void *signature, size_t signature_len)
{
	(void)signature;
	(void)signature_len;
	return (archive_read_support_filter_program(a, cmd));
}

#if ARCHIVE_VERSION_NUMBER < 4000000
int
archive_read_support_compression_program(struct archive *a, const char *cmd)
{
	return (archive_read_support_filter_program(a, cmd));
}

int
archive_read_support_compression_program_signature(struct archive *a,
    const char *cmd, const void *signature, size_t signature_len)
{
	return (archive_read_support_filter_program_signature(a, cmd,
	    signature, signature_len));
}

int
archive_write_set_compression_program(struct archive *a, const char *cmd)
{
	return (archive_write_add_filter_program(a, cmd));
}
#endif

int
__archive_read_program(struct archive_read_filter *f, const char *cmd)
{
	(void)cmd;
	archive_set_error(&f->archive->archive, ARCHIVE_ERRNO_MISC, "%s",
	    no_programs);
	return (ARCHIVE_FATAL);
}

int
archive_write_add_filter_program(struct archive *a, const char *cmd)
{
	(void)cmd;
	archive_set_error(a, ARCHIVE_ERRNO_MISC, "%s", no_programs);
	return (ARCHIVE_FATAL);
}

struct archive_write_program_data {
	int unused;
};

struct archive_write_program_data *
__archive_write_program_allocate(const char *program)
{
	(void)program;
	return (calloc(1, sizeof(struct archive_write_program_data)));
}

int
__archive_write_program_free(struct archive_write_program_data *data)
{
	free(data);
	return (ARCHIVE_OK);
}

int
__archive_write_program_open(struct archive_write_filter *f,
    struct archive_write_program_data *data, const char *cmd)
{
	(void)data;
	(void)cmd;
	archive_set_error(f->archive, ARCHIVE_ERRNO_MISC, "%s", no_programs);
	return (ARCHIVE_FATAL);
}

int
__archive_write_program_write(struct archive_write_filter *f,
    struct archive_write_program_data *data, const void *buff, size_t length)
{
	(void)data;
	(void)buff;
	(void)length;
	archive_set_error(f->archive, ARCHIVE_ERRNO_MISC, "%s", no_programs);
	return (ARCHIVE_FATAL);
}

int
__archive_write_program_close(struct archive_write_filter *f,
    struct archive_write_program_data *data)
{
	(void)f;
	(void)data;
	return (ARCHIVE_OK);
}

#endif /* __DOS64__ */