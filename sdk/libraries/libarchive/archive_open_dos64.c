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
 * DOS64: archives read from and written to files on DOS64's API, by name or by
 * a handle the program opened, in place of archive_read_open_fd.c,
 * archive_read_open_filename.c, archive_write_open_fd.c and
 * archive_write_open_filename.c.
 *
 * DOS files have no inode numbers to tell one from another with, so libarchive
 * is not told which file is the archive: neither archive_write_header() nor
 * archive_read_extract() leaves it out by itself.
 */

#include "archive_platform.h"

#if defined(__DOS64__)

#include <stdlib.h>
#include <string.h>

#include "archive.h"
#include "archive_private.h"
#include "archive_string.h"

/*
 * Reading.
 */

struct read_data {
	int64_t	 handle;	/* -1 when it is not open. */
	int	 by_name;	/* Not archive_read_open_fd()'s. */
	size_t	 block_size;
	void	*buffer;
	int64_t	 size;		/* A file's size; -1 for a device. */
	char	 name[1];	/* Empty for the standard input. */
};

static void
read_error(struct archive *a, const struct read_data *mine, const char *what)
{
	if (!mine->by_name)
		archive_set_error(a, errno, "%s handle %d", what,
		    (int)mine->handle);
	else if (mine->name[0] == '\0')
		archive_set_error(a, errno, "%s the standard input", what);
	else
		archive_set_error(a, errno, "%s '%s'", what, mine->name);
}

/* What is open, and a buffer for it. */
static int
read_prepare(struct archive *a, struct read_data *mine)
{
	dos64_file_info info;

	if (__la_dos64_result(dos64_handle_info(mine->handle, &info)) < 0) {
		read_error(a, mine, "Can't read");
		return (ARCHIVE_FATAL);
	}
	mine->size = -1;
	if (__la_dos64_is_file(&info)) {
		mine->size = (int64_t)info.size;
		/* Any size will do for a file, and large ones are faster. */
		if (mine->by_name) {
			size_t block_size = 64 * 1024;

			while (block_size < mine->block_size &&
			    block_size < 64 * 1024 * 1024)
				block_size *= 2;
			mine->block_size = block_size;
		}
	}
	mine->buffer = malloc(mine->block_size);
	if (mine->buffer == NULL) {
		archive_set_error(a, ENOMEM, "No memory");
		return (ARCHIVE_FATAL);
	}
	return (ARCHIVE_OK);
}

static void
read_release(struct read_data *mine)
{
	if (mine->handle >= 0 && mine->by_name && mine->name[0] != '\0')
		dos64_close(mine->handle);
	mine->handle = -1;
	free(mine->buffer);
	mine->buffer = NULL;
}

static int
read_open(struct archive *a, void *client_data)
{
	struct read_data *mine = client_data;

	archive_clear_error(a);
	if (mine->name[0] == '\0')
		mine->handle = DOS64_STDIN;
	else {
		mine->handle = __la_dos64_result(dos64_open(mine->name,
		    DOS64_OPEN_READ | DOS64_OPEN_NO_INHERIT, 0));
		if (mine->handle < 0) {
			read_error(a, mine, "Failed to open");
			return (ARCHIVE_FATAL);
		}
	}
	if (read_prepare(a, mine) != ARCHIVE_OK) {
		read_release(mine);
		return (ARCHIVE_FATAL);
	}
	return (ARCHIVE_OK);
}

static ssize_t
read_read(struct archive *a, void *client_data, const void **buff)
{
	struct read_data *mine = client_data;
	int64_t bytes;

	*buff = mine->buffer;
	bytes = __la_dos64_result(dos64_read(mine->handle, mine->buffer,
	    mine->block_size));
	if (bytes < 0)
		read_error(a, mine, "Error reading");
	return ((ssize_t)bytes);
}

static int64_t
read_skip(struct archive *a, void *client_data, int64_t request)
{
	struct read_data *mine = client_data;
	int64_t old_offset, new_offset;

	/* With 0, libarchive reads what it wants to skip. */
	if (mine->size < 0)
		return (0);
	/* A handle's program gets it back a whole number of blocks on. */
	if (!mine->by_name)
		request -= request % (int64_t)mine->block_size;
	if (request <= 0)
		return (0);
	old_offset = dos64_seek(mine->handle, 0, DOS64_SEEK_CURRENT);
	if (old_offset >= 0) {
		/* Not past the end, which reading finds. */
		if (old_offset >= mine->size ||
		    request > mine->size - old_offset)
			return (0);
		new_offset = dos64_seek(mine->handle, request,
		    DOS64_SEEK_CURRENT);
		if (new_offset >= 0)
			return (new_offset - old_offset);
		old_offset = new_offset;
	}
	__la_dos64_error(old_offset);
	read_error(a, mine, "Error seeking in");
	return (-1);
}

static int64_t
read_seek(struct archive *a, void *client_data, int64_t request, int whence)
{
	struct read_data *mine = client_data;
	int64_t offset;
	int origin;

	switch (whence) {
	case SEEK_CUR:
		origin = DOS64_SEEK_CURRENT;
		break;
	case SEEK_END:
		origin = DOS64_SEEK_END;
		break;
	default:
		origin = DOS64_SEEK_SET;
		break;
	}
	offset = __la_dos64_result(dos64_seek(mine->handle, request, origin));
	if (offset < 0) {
		read_error(a, mine, "Error seeking in");
		return (ARCHIVE_FAILED);
	}
	return (offset);
}

static int
read_close(struct archive *a, void *client_data)
{
	(void)a; /* UNUSED */
	read_release(client_data);
	free(client_data);
	return (ARCHIVE_OK);
}

static int
read_switch(struct archive *a, void *client_data1, void *client_data2)
{
	read_release(client_data1);
	return (read_open(a, client_data2));
}

static void
read_set_callbacks(struct archive *a)
{
	archive_read_set_read_callback(a, read_read);
	archive_read_set_skip_callback(a, read_skip);
	archive_read_set_seek_callback(a, read_seek);
	archive_read_set_close_callback(a, read_close);
}

/* One more file of the archive, by its name. */
static int
read_append(struct archive *a, const char *name, size_t block_size)
{
	struct read_data *mine;
	size_t length = strlen(name);

	mine = calloc(1, sizeof(*mine) + length);
	if (mine == NULL) {
		archive_set_error(a, ENOMEM, "No memory");
		return (ARCHIVE_FATAL);
	}
	mine->handle = -1;
	mine->by_name = 1;
	mine->block_size = block_size;
	memcpy(mine->name, name, length + 1);
	if (archive_read_append_callback_data(a, mine) != ARCHIVE_OK) {
		free(mine);
		return (ARCHIVE_FATAL);
	}
	return (ARCHIVE_OK);
}

static int
read_open_names(struct archive *a)
{
	read_set_callbacks(a);
	archive_read_set_open_callback(a, read_open);
	archive_read_set_switch_callback(a, read_switch);
	return (archive_read_open1(a));
}

int
archive_read_open_file(struct archive *a, const char *filename,
    size_t block_size)
{
	return (archive_read_open_filename(a, filename, block_size));
}

int
archive_read_open_filename(struct archive *a, const char *filename,
    size_t block_size)
{
	const char *filenames[2];

	filenames[0] = filename;
	filenames[1] = NULL;
	return (archive_read_open_filenames(a, filenames, block_size));
}

int
archive_read_open_filenames(struct archive *a, const char **filenames,
    size_t block_size)
{
	const char *filename = filenames == NULL ? NULL : *filenames;

	archive_clear_error(a);
	/* No name at all is the standard input's. */
	do {
		if (read_append(a, filename == NULL ? "" : filename,
		    block_size) != ARCHIVE_OK)
			return (ARCHIVE_FATAL);
		if (filename == NULL)
			break;
		filename = *++filenames;
	} while (filename != NULL && filename[0] != '\0');
	return (read_open_names(a));
}

int
archive_read_open_filename_w(struct archive *a, const wchar_t *wfilename,
    size_t block_size)
{
	struct archive_string name;
	int r;

	archive_clear_error(a);
	archive_string_init(&name);
	/* DOS64's names are UTF-8. */
	if (wfilename != NULL && archive_string_append_from_wcs(&name,
	    wfilename, wcslen(wfilename)) != 0) {
		if (errno == ENOMEM)
			archive_set_error(a, errno, "Can't allocate memory");
		else
			archive_set_error(a, EINVAL,
			    "Failed to convert a wide-character"
			    " filename to a multi-byte filename");
		archive_string_free(&name);
		return (ARCHIVE_FATAL);
	}
	r = archive_read_open_filename(a, name.s, block_size);
	archive_string_free(&name);
	return (r);
}

int
archive_read_open_fd(struct archive *a, int fd, size_t block_size)
{
	struct read_data *mine;
	int r;

	archive_clear_error(a);
	mine = calloc(1, sizeof(*mine));
	if (mine == NULL) {
		archive_set_error(a, ENOMEM, "No memory");
		return (ARCHIVE_FATAL);
	}
	mine->handle = fd;
	mine->block_size = block_size;
	r = read_prepare(a, mine);
	if (r == ARCHIVE_OK) {
		read_set_callbacks(a);
		r = archive_read_set_callback_data(a, mine);
	}
	if (r != ARCHIVE_OK) {
		read_release(mine);
		free(mine);
		return (r);
	}
	return (archive_read_open1(a));
}

/*
 * Writing.
 */

struct write_data {
	int64_t			handle;		/* -1 when it is not open. */
	int			by_name;
	struct archive_mstring	filename;
};

static int
write_open(struct archive *a, void *client_data)
{
	struct write_data *mine = client_data;
	dos64_file_info info;
	const char *name = NULL;
	const wchar_t *wide = NULL;

	if (mine->by_name) {
		if (archive_mstring_get_mbs(a, &mine->filename, &name) != 0) {
			if (errno == ENOMEM)
				archive_set_error(a, errno, "No memory");
			else {
				archive_mstring_get_wcs(a, &mine->filename,
				    &wide);
				archive_set_error(a, errno,
				    "Can't convert '%ls' to MBS", wide);
			}
			return (ARCHIVE_FATAL);
		}
		mine->handle = __la_dos64_result(dos64_open(name,
		    DOS64_OPEN_WRITE | DOS64_OPEN_CREATE |
		    DOS64_OPEN_TRUNCATE | DOS64_OPEN_NO_INHERIT, 0));
		if (mine->handle < 0) {
			archive_set_error(a, errno, "Failed to open '%s'",
			    name);
			return (ARCHIVE_FATAL);
		}
	}
	if (__la_dos64_result(dos64_handle_info(mine->handle, &info)) < 0) {
		archive_set_error(a, errno, "Can't write handle %d",
		    (int)mine->handle);
		return (ARCHIVE_FATAL);
	}

	/* Pads the last block of a device, and of the standard output, as
	 * libarchive does elsewhere, unless the program says otherwise. */
	if (archive_write_get_bytes_in_last_block(a) < 0)
		archive_write_set_bytes_in_last_block(a,
		    !__la_dos64_is_file(&info) ||
		    mine->handle == DOS64_STDOUT ? 0 : 1);
	return (ARCHIVE_OK);
}

static ssize_t
write_write(struct archive *a, void *client_data, const void *buff,
    size_t length)
{
	struct write_data *mine = client_data;
	ssize_t bytes;

	bytes = __la_dos64_written(dos64_write(mine->handle, buff, length),
	    length);
	if (bytes < 0)
		archive_set_error(a, errno, "Write error");
	return (bytes);
}

static int
write_close(struct archive *a, void *client_data)
{
	struct write_data *mine = client_data;
	int64_t result = 0;

	if (mine->by_name && mine->handle >= 0)
		result = __la_dos64_result(dos64_close(mine->handle));
	mine->handle = -1;
	if (result < 0) {
		archive_set_error(a, errno, "Write error");
		return (ARCHIVE_FATAL);
	}
	return (ARCHIVE_OK);
}

static int
write_free(struct archive *a, void *client_data)
{
	struct write_data *mine = client_data;

	(void)a; /* UNUSED */
	if (mine == NULL)
		return (ARCHIVE_OK);
	/* Still open when it could not be written. */
	if (mine->by_name && mine->handle >= 0)
		dos64_close(mine->handle);
	archive_mstring_clean(&mine->filename);
	free(mine);
	return (ARCHIVE_OK);
}

static int
write_open_name(struct archive *a, const char *name, const wchar_t *wide)
{
	struct write_data *mine;
	int r;

	archive_check_magic(a, ARCHIVE_WRITE_MAGIC, ARCHIVE_STATE_NEW,
	    "archive_write_open_filename");
	mine = calloc(1, sizeof(*mine));
	if (mine == NULL) {
		archive_set_error(a, ENOMEM, "No memory");
		return (ARCHIVE_FATAL);
	}
	mine->handle = -1;
	mine->by_name = 1;
	if (name != NULL)
		r = archive_mstring_copy_mbs(&mine->filename, name);
	else
		r = archive_mstring_copy_wcs(&mine->filename, wide);
	if (r < 0) {
		free(mine);
		archive_set_error(a, ENOMEM, "No memory");
		return (ARCHIVE_FATAL);
	}
	return (archive_write_open2(a, mine, write_open, write_write,
	    write_close, write_free));
}

int
archive_write_open_file(struct archive *a, const char *filename)
{
	return (archive_write_open_filename(a, filename));
}

int
archive_write_open_filename(struct archive *a, const char *filename)
{
	if (filename == NULL || filename[0] == '\0')
		return (archive_write_open_fd(a, DOS64_STDOUT));
	return (write_open_name(a, filename, NULL));
}

int
archive_write_open_filename_w(struct archive *a, const wchar_t *filename)
{
	if (filename == NULL || filename[0] == L'\0')
		return (archive_write_open_fd(a, DOS64_STDOUT));
	return (write_open_name(a, NULL, filename));
}

int
archive_write_open_fd(struct archive *a, int fd)
{
	struct write_data *mine;

	archive_check_magic(a, ARCHIVE_WRITE_MAGIC, ARCHIVE_STATE_NEW,
	    "archive_write_open_fd");
	mine = calloc(1, sizeof(*mine));
	if (mine == NULL) {
		archive_set_error(a, ENOMEM, "No memory");
		return (ARCHIVE_FATAL);
	}
	mine->handle = fd;
	return (archive_write_open2(a, mine, write_open, write_write, NULL,
	    write_free));
}

#endif /* __DOS64__ */