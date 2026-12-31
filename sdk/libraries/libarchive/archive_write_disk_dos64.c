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
 * DOS64: archive_write_disk on DOS64's API. DOS has no links, owners
 * or devices: a hard link is extracted as a copy of the file it names, and
 * symbolic links, devices, FIFOs and sockets are skipped with a warning. A
 * file without write permission gets the read-only attribute, and the file
 * flags rdonly, hidden and system are DOS's attributes. Directories get their
 * times when the archive is closed, after what is extracted into them.
 * ARCHIVE_EXTRACT_OWNER, _ACL, _XATTR and _SPARSE have nothing to do on DOS,
 * and the archive being read cannot be recognized among the files extracted:
 * DOS files have no inode numbers.
 */

#include "archive_platform.h"

#if defined(__DOS64__)

#include <stdlib.h>
#include <string.h>

#include "archive.h"
#include "archive_entry.h"
#include "archive_private.h"
#include "archive_random_private.h"
#include "archive_string.h"
#include "archive_write_disk_private.h"

#define	DOS64_PATH_SIZE	768
#define	COPY_SIZE	(64 * 1024)

/* A directory's times, set when the archive is closed. */
struct fixup_entry {
	struct fixup_entry	*next;
	char			*name;
	int			 times_set;
	dos64_time		 created;
	dos64_time		 modified;
	dos64_time		 accessed;
};

struct archive_write_disk {
	struct archive		 archive;

	int			 flags;
	time_t			 start_time;
	struct fixup_entry	*fixup_list;
	int64_t			 total_bytes_written;

	int64_t			(*lookup_gid)(void *private, const char *gname,
				    int64_t gid);
	void			(*cleanup_gid)(void *private);
	void			*lookup_gid_data;
	int64_t			(*lookup_uid)(void *private, const char *uname,
				    int64_t uid);
	void			(*cleanup_uid)(void *private);
	void			*lookup_uid_data;

	/* The entry being extracted. */
	struct archive_entry	*entry;
	struct archive_string	 name;		/* Cleaned up, with '\'. */
	struct archive_string	 temp;		/* ARCHIVE_EXTRACT_SAFE_WRITES */
	int64_t			 handle;
	int64_t			 filesize;	/* -1 when it is not known. */
	int64_t			 offset;	/* Of the next data. */
	int64_t			 handle_offset;	/* The handle's position. */
};

static int	_archive_write_disk_close(struct archive *);
static int	_archive_write_disk_free(struct archive *);
static int	_archive_write_disk_header(struct archive *,
		    struct archive_entry *);
static int64_t	_archive_write_disk_filter_bytes(struct archive *, int);
static int	_archive_write_disk_finish_entry(struct archive *);
static ssize_t	_archive_write_disk_data(struct archive *, const void *,
		    size_t);
static ssize_t	_archive_write_disk_data_block(struct archive *,
		    const void *, size_t, int64_t);

static const struct archive_vtable
archive_write_disk_vtable = {
	.archive_close = _archive_write_disk_close,
	.archive_filter_bytes = _archive_write_disk_filter_bytes,
	.archive_free = _archive_write_disk_free,
	.archive_write_header = _archive_write_disk_header,
	.archive_write_finish_entry = _archive_write_disk_finish_entry,
	.archive_write_data = _archive_write_disk_data,
	.archive_write_data_block = _archive_write_disk_data_block,
};

static int
set_dos64_error(struct archive_write_disk *a, int64_t result,
    const char *what, const char *path)
{
	__la_dos64_error(result);
	archive_set_error(&a->archive, errno, "%s '%s'", what, path);
	return (ARCHIVE_FAILED);
}

static void
time_of(time_t t, long nanos, dos64_time *time)
{
	__la_dos64_to_time(t, time);
	if (time->year != 0)
		time->hundredths = (uint8_t)(nanos / 10000000L);
}

static int64_t
_archive_write_disk_filter_bytes(struct archive *_a, int n)
{
	struct archive_write_disk *a = (struct archive_write_disk *)_a;
	(void)n; /* UNUSED */
	if (n == -1 || n == 0)
		return (a->total_bytes_written);
	return (-1);
}

int
archive_write_disk_set_options(struct archive *_a, int flags)
{
	struct archive_write_disk *a = (struct archive_write_disk *)_a;

	a->flags = flags;
	return (ARCHIVE_OK);
}

int
archive_write_disk_set_skip_file(struct archive *_a, la_int64_t d,
    la_int64_t i)
{
	/* DOS files have no inode numbers to recognize the archive by. */
	archive_check_magic(_a, ARCHIVE_WRITE_DISK_MAGIC,
	    ARCHIVE_STATE_ANY, "archive_write_disk_set_skip_file");
	(void)d; /* UNUSED */
	(void)i; /* UNUSED */
	return (ARCHIVE_OK);
}

int
archive_write_disk_set_group_lookup(struct archive *_a,
    void *private_data,
    la_int64_t (*lookup_gid)(void *private, const char *gname, la_int64_t gid),
    void (*cleanup_gid)(void *private))
{
	struct archive_write_disk *a = (struct archive_write_disk *)_a;
	archive_check_magic(&a->archive, ARCHIVE_WRITE_DISK_MAGIC,
	    ARCHIVE_STATE_ANY, "archive_write_disk_set_group_lookup");

	if (a->cleanup_gid != NULL && a->lookup_gid_data != NULL)
		(a->cleanup_gid)(a->lookup_gid_data);

	a->lookup_gid = lookup_gid;
	a->cleanup_gid = cleanup_gid;
	a->lookup_gid_data = private_data;
	return (ARCHIVE_OK);
}

int
archive_write_disk_set_user_lookup(struct archive *_a,
    void *private_data,
    int64_t (*lookup_uid)(void *private, const char *uname, int64_t uid),
    void (*cleanup_uid)(void *private))
{
	struct archive_write_disk *a = (struct archive_write_disk *)_a;
	archive_check_magic(&a->archive, ARCHIVE_WRITE_DISK_MAGIC,
	    ARCHIVE_STATE_ANY, "archive_write_disk_set_user_lookup");

	if (a->cleanup_uid != NULL && a->lookup_uid_data != NULL)
		(a->cleanup_uid)(a->lookup_uid_data);

	a->lookup_uid = lookup_uid;
	a->cleanup_uid = cleanup_uid;
	a->lookup_uid_data = private_data;
	return (ARCHIVE_OK);
}

int64_t
archive_write_disk_gid(struct archive *_a, const char *name, la_int64_t id)
{
	struct archive_write_disk *a = (struct archive_write_disk *)_a;
	archive_check_magic(&a->archive, ARCHIVE_WRITE_DISK_MAGIC,
		ARCHIVE_STATE_ANY, "archive_write_disk_gid");
	if (a->lookup_gid)
		return (a->lookup_gid)(a->lookup_gid_data, name, id);
	return (id);
}

int64_t
archive_write_disk_uid(struct archive *_a, const char *name, la_int64_t id)
{
	struct archive_write_disk *a = (struct archive_write_disk *)_a;
	archive_check_magic(&a->archive, ARCHIVE_WRITE_DISK_MAGIC,
		ARCHIVE_STATE_ANY, "archive_write_disk_uid");
	if (a->lookup_uid)
		return (a->lookup_uid)(a->lookup_uid_data, name, id);
	return (id);
}

struct archive *
archive_write_disk_new(void)
{
	struct archive_write_disk *a;

	a = calloc(1, sizeof(*a));
	if (a == NULL)
		return (NULL);
	a->archive.magic = ARCHIVE_WRITE_DISK_MAGIC;
	a->archive.state = ARCHIVE_STATE_HEADER;
	a->archive.vtable = &archive_write_disk_vtable;
	a->start_time = time(NULL);
	a->handle = -1;
	archive_string_init(&a->name);
	archive_string_init(&a->temp);
	return (&a->archive);
}

/*
 * Makes an archive's path one for DOS: '\' separates, '..' and absolute paths
 * are refused when asked, "." and empty elements go, and the characters DOS
 * names cannot hold become '_'.
 */
static int
cleanup_pathname(struct archive_write_disk *a)
{
	char *name = a->name.s, *dest, *src, *p, *top;
	int absolute = 0, separator = 0;

	if (*name == '\0') {
		archive_set_error(&a->archive, ARCHIVE_ERRNO_MISC,
		    "Invalid empty pathname");
		return (ARCHIVE_FAILED);
	}
	for (p = name; *p != '\0'; p++)
		if (*p == '/')
			*p = '\\';

	p = name;
	if (p[0] == '\\' && p[1] == '\\') {
		archive_set_error(&a->archive, ARCHIVE_ERRNO_MISC,
		    "Path is a network path");
		return (ARCHIVE_FAILED);
	}
	if (((p[0] >= 'a' && p[0] <= 'z') || (p[0] >= 'A' && p[0] <= 'Z')) &&
	    p[1] == ':') {
		if (p[2] == '\0') {
			archive_set_error(&a->archive, ARCHIVE_ERRNO_MISC,
			    "Path is a drive name");
			return (ARCHIVE_FAILED);
		}
		absolute = 1;
		p += 2;
	}
	if (p[0] == '\\')
		absolute = 1;
	if (absolute && (a->flags & ARCHIVE_EXTRACT_SECURE_NOABSOLUTEPATHS)) {
		archive_set_error(&a->archive, ARCHIVE_ERRNO_MISC,
		    "Path is absolute");
		return (ARCHIVE_FAILED);
	}

	top = dest = src = p;
	for (; *p != '\0'; p++)
		if (*p == ':' || *p == '*' || *p == '?' || *p == '"' ||
		    *p == '<' || *p == '>' || *p == '|')
			*p = '_';
	if (*src == '\\')
		separator = *src++;

	for (;;) {
		if (src[0] == '\0')
			break;
		else if (src[0] == '\\') {
			src++;
			continue;
		} else if (src[0] == '.') {
			if (src[1] == '\0')
				break;
			else if (src[1] == '\\') {
				src += 2;
				continue;
			} else if (src[1] == '.' &&
			    (src[2] == '\\' || src[2] == '\0') &&
			    (a->flags & ARCHIVE_EXTRACT_SECURE_NODOTDOT)) {
				archive_set_error(&a->archive,
				    ARCHIVE_ERRNO_MISC, "Path contains '..'");
				return (ARCHIVE_FAILED);
			}
		}
		if (separator)
			*dest++ = '\\';
		while (*src != '\0' && *src != '\\')
			*dest++ = *src++;
		if (*src == '\0')
			break;
		separator = *src++;
	}
	if (dest == top) {
		if (separator)
			*dest++ = '\\';
		else
			*dest++ = '.';
	}
	*dest = '\0';
	a->name.length = strlen(a->name.s);
	return (ARCHIVE_OK);
}

/* Creates the directories @p path names, without its last element. */
static int
create_parent_dirs(struct archive_write_disk *a, const char *path)
{
	char partial[DOS64_PATH_SIZE];
	const char *p;
	size_t length;
	int64_t result;

	p = path;
	if (p[0] != '\0' && p[1] == ':')
		p += 2;
	if (*p == '\\')
		p++;
	for (; (p = strchr(p, '\\')) != NULL; p++) {
		length = (size_t)(p - path);
		if (length >= sizeof(partial)) {
			archive_set_error(&a->archive, ENAMETOOLONG,
			    "Path is too long '%s'", path);
			return (ARCHIVE_FAILED);
		}
		memcpy(partial, path, length);
		partial[length] = '\0';
		result = dos64_get_attributes(partial);
		if (result >= 0) {
			if (result & DOS64_ATTR_DIRECTORY)
				continue;
			if (a->flags & ARCHIVE_EXTRACT_NO_OVERWRITE) {
				archive_set_error(&a->archive, EEXIST,
				    "Can't create directory '%s'", partial);
				return (ARCHIVE_FAILED);
			}
			dos64_set_attributes(partial, 0);
			result = dos64_delete(partial);
			if (result < 0)
				return (set_dos64_error(a, result,
				    "Can't create directory: Conflicting file "
				    "cannot be removed", partial));
		} else if (a->flags & ARCHIVE_EXTRACT_NO_AUTODIR) {
			archive_set_error(&a->archive, ENOENT,
			    "Directory does not exist '%s'", partial);
			return (ARCHIVE_FAILED);
		}
		result = dos64_mkdir(partial);
		if (result < 0)
			return (set_dos64_error(a, result,
			    "Can't create directory", partial));
	}
	return (ARCHIVE_OK);
}

/* Remembers a directory's times, to set them when the archive is closed. */
static int
add_fixup(struct archive_write_disk *a)
{
	struct archive_entry *entry = a->entry;
	struct fixup_entry *fe;

	if ((a->flags & ARCHIVE_EXTRACT_TIME) == 0 ||
	    !archive_entry_mtime_is_set(entry))
		return (ARCHIVE_OK);
	fe = calloc(1, sizeof(*fe));
	if (fe == NULL || (fe->name = strdup(a->name.s)) == NULL) {
		free(fe);
		archive_set_error(&a->archive, ENOMEM, "Out of memory");
		return (ARCHIVE_FATAL);
	}
	time_of(archive_entry_mtime(entry), archive_entry_mtime_nsec(entry),
	    &fe->modified);
	if (archive_entry_atime_is_set(entry))
		time_of(archive_entry_atime(entry),
		    archive_entry_atime_nsec(entry), &fe->accessed);
	if (archive_entry_birthtime_is_set(entry))
		time_of(archive_entry_birthtime(entry),
		    archive_entry_birthtime_nsec(entry), &fe->created);
	fe->times_set = 1;
	fe->next = a->fixup_list;
	a->fixup_list = fe;
	return (ARCHIVE_OK);
}

/* The attributes the entry's mode and file flags give. */
static unsigned
attributes_of(struct archive_write_disk *a)
{
	unsigned long set, clear;
	unsigned attributes = 0;

	if ((archive_entry_perm(a->entry) & 0222) == 0)
		attributes |= DOS64_ATTR_READ_ONLY;
	if (a->flags & ARCHIVE_EXTRACT_FFLAGS) {
		archive_entry_fflags(a->entry, &set, &clear);
		attributes |= (unsigned)set & (DOS64_ATTR_READ_ONLY |
		    DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM);
		attributes &= ~((unsigned)clear & (DOS64_ATTR_READ_ONLY |
		    DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM));
	}
	return (attributes);
}

static int
create_directory(struct archive_write_disk *a)
{
	int64_t result;
	unsigned attributes;

	result = dos64_get_attributes(a->name.s);
	if (result >= 0 && (result & DOS64_ATTR_DIRECTORY)) {
		/* Existing directories keep their settings. */
		if (a->flags & ARCHIVE_EXTRACT_NO_OVERWRITE)
			return (ARCHIVE_OK);
	} else {
		if (result >= 0) {
			if (a->flags & ARCHIVE_EXTRACT_NO_OVERWRITE) {
				archive_set_error(&a->archive, EEXIST,
				    "Can't create directory '%s'", a->name.s);
				return (ARCHIVE_FAILED);
			}
			dos64_set_attributes(a->name.s, 0);
			result = dos64_delete(a->name.s);
			if (result < 0)
				return (set_dos64_error(a, result,
				    "Can't create directory: Conflicting file "
				    "cannot be removed", a->name.s));
		}
		result = dos64_mkdir(a->name.s);
		if (result < 0)
			return (set_dos64_error(a, result,
			    "Can't create directory", a->name.s));
	}
	attributes = attributes_of(a) & ~DOS64_ATTR_READ_ONLY;
	if (attributes != 0)
		dos64_set_attributes(a->name.s,
		    attributes | DOS64_ATTR_DIRECTORY);
	return (add_fixup(a));
}

/* Copies the file a hard link names, as DOS has no links. */
static int
copy_file(struct archive_write_disk *a, const char *from)
{
	int64_t source, got, put;
	char *buffer;
	int r = ARCHIVE_OK;

	source = dos64_open(from, DOS64_OPEN_READ, 0);
	if (source < 0)
		return (set_dos64_error(a, source, "Can't open", from));
	buffer = malloc(COPY_SIZE);
	if (buffer == NULL) {
		dos64_close(source);
		archive_set_error(&a->archive, ENOMEM, "Out of memory");
		return (ARCHIVE_FATAL);
	}
	while ((got = dos64_read(source, buffer, COPY_SIZE)) > 0) {
		put = dos64_write(a->handle, buffer, (size_t)got);
		if (put != got) {
			r = set_dos64_error(a, put < 0 ? put :
			    -DOS64_E_DISK_FULL, "Can't write", a->name.s);
			break;
		}
		a->handle_offset += put;
	}
	if (got < 0)
		r = set_dos64_error(a, got, "Can't read", from);
	free(buffer);
	dos64_close(source);
	return (r);
}

static int
create_file(struct archive_write_disk *a)
{
	struct archive_string link, name;
	dos64_file_info info;
	const char *target, *path;
	int64_t result;
	int r;

	result = dos64_get_info(a->name.s, &info);
	if (result >= 0) {
		if (a->flags & ARCHIVE_EXTRACT_NO_OVERWRITE) {
			archive_entry_unset_size(a->entry);
			a->filesize = 0;
			return (ARCHIVE_OK);
		}
		if ((a->flags & ARCHIVE_EXTRACT_NO_OVERWRITE_NEWER) &&
		    !(info.attributes & DOS64_ATTR_DIRECTORY) &&
		    archive_entry_mtime_is_set(a->entry) &&
		    __la_dos64_time(&info.modified) >=
		    archive_entry_mtime(a->entry)) {
			archive_entry_unset_size(a->entry);
			a->filesize = 0;
			return (ARCHIVE_OK);
		}
		if (info.attributes & DOS64_ATTR_DIRECTORY) {
			result = dos64_rmdir(a->name.s);
			if (result < 0)
				return (set_dos64_error(a, result,
				    "Can't replace existing directory with "
				    "non-directory", a->name.s));
		} else if (!(a->flags & ARCHIVE_EXTRACT_SAFE_WRITES)) {
			dos64_set_attributes(a->name.s, 0);
			result = dos64_delete(a->name.s);
			if (result < 0)
				return (set_dos64_error(a, result,
				    "Can't unlink already-existing object",
				    a->name.s));
		}
	}

	/* ARCHIVE_EXTRACT_SAFE_WRITES: a new file, renamed at the end. */
	path = a->name.s;
	if ((a->flags & ARCHIVE_EXTRACT_SAFE_WRITES) && result >= 0) {
		char random[6];
		static const char digits[] = "0123456789ABCDEF";
		size_t i;

		archive_string_copy(&a->temp, &a->name);
		while (a->temp.length > 0 &&
		    a->temp.s[a->temp.length - 1] != '\\' &&
		    a->temp.s[a->temp.length - 1] != ':')
			a->temp.length--;
		archive_strcat(&a->temp, "LA");
		archive_random(random, sizeof(random));
		for (i = 0; i < sizeof(random); i++)
			archive_strappend_char(&a->temp,
			    digits[(unsigned char)random[i] & 15]);
		archive_strcat(&a->temp, ".$$$");
		path = a->temp.s;
	}

	a->handle = dos64_open(path, DOS64_OPEN_WRITE | DOS64_OPEN_CREATE |
	    DOS64_OPEN_TRUNCATE | DOS64_OPEN_NO_INHERIT, 0);
	if (a->handle < 0) {
		result = a->handle;
		a->handle = -1;
		archive_string_empty(&a->temp);
		return (set_dos64_error(a, result, "Can't create", path));
	}

	target = archive_entry_hardlink(a->entry);
	if (target != NULL && a->filesize <= 0) {
		/* The link's target, cleaned up as the entry's name is. */
		archive_string_init(&link);
		archive_string_init(&name);
		archive_string_copy(&name, &a->name);
		archive_strcpy(&a->name, target);
		r = cleanup_pathname(a);
		archive_string_copy(&link, &a->name);
		archive_string_copy(&a->name, &name);
		if (r == ARCHIVE_OK)
			r = copy_file(a, link.s);
		archive_string_free(&link);
		archive_string_free(&name);
		a->filesize = 0;
		return (r);
	}
	return (ARCHIVE_OK);
}

static int
_archive_write_disk_header(struct archive *_a, struct archive_entry *entry)
{
	struct archive_write_disk *a = (struct archive_write_disk *)_a;
	int r;

	archive_check_magic(&a->archive, ARCHIVE_WRITE_DISK_MAGIC,
	    ARCHIVE_STATE_HEADER | ARCHIVE_STATE_DATA,
	    "archive_write_disk_header");
	archive_clear_error(&a->archive);
	if (a->archive.state & ARCHIVE_STATE_DATA) {
		r = _archive_write_disk_finish_entry(&a->archive);
		if (r == ARCHIVE_FATAL)
			return (r);
	}

	archive_entry_free(a->entry);
	a->entry = archive_entry_clone(entry);
	if (a->entry == NULL) {
		archive_set_error(&a->archive, ENOMEM, "Out of memory");
		return (ARCHIVE_FATAL);
	}
	a->handle = -1;
	a->offset = 0;
	a->handle_offset = 0;
	a->filesize = archive_entry_size_is_set(a->entry) ?
	    archive_entry_size(a->entry) : -1;
	archive_string_empty(&a->temp);
	archive_strcpy(&a->name, archive_entry_pathname(a->entry));

	r = cleanup_pathname(a);
	if (r == ARCHIVE_OK)
		r = create_parent_dirs(a, a->name.s);
	if (r == ARCHIVE_OK) {
		switch (archive_entry_filetype(a->entry)) {
		case AE_IFDIR:
			r = create_directory(a);
			break;
		case AE_IFREG:
		case 0:	/* A hard link. */
			r = create_file(a);
			break;
		case AE_IFLNK:
			archive_set_error(&a->archive, ARCHIVE_ERRNO_MISC,
			    "Can't create symbolic link '%s': DOS has no "
			    "links", a->name.s);
			r = ARCHIVE_WARN;
			break;
		default:
			archive_set_error(&a->archive, ARCHIVE_ERRNO_MISC,
			    "Can't create '%s': DOS has no devices, FIFOs "
			    "or sockets", a->name.s);
			r = ARCHIVE_WARN;
			break;
		}
	}

	if (r >= ARCHIVE_WARN)
		a->archive.state = ARCHIVE_STATE_DATA;
	/* Without an open file there is nothing to write data to. */
	if (a->handle < 0) {
		archive_entry_set_size(entry, 0);
		a->filesize = 0;
	}
	return (r);
}

static ssize_t
write_data_block(struct archive_write_disk *a, const char *buff, size_t size)
{
	size_t start_size = size;
	int64_t result;

	if (size == 0)
		return (ARCHIVE_OK);
	if (a->filesize == 0 || a->handle < 0) {
		archive_set_error(&a->archive, 0,
		    "Attempt to write to an empty file");
		return (ARCHIVE_WARN);
	}
	if (a->filesize >= 0) {
		if (a->offset >= a->filesize)
			return (start_size);
		if (a->offset + (int64_t)size > a->filesize)
			size = (size_t)(a->filesize - a->offset);
	}
	if (a->offset != a->handle_offset) {
		result = dos64_seek(a->handle, a->offset, DOS64_SEEK_SET);
		if (result < 0) {
			__la_dos64_error(result);
			archive_set_error(&a->archive, errno, "Seek failed");
			return (ARCHIVE_FATAL);
		}
		a->handle_offset = a->offset;
	}
	while (size > 0) {
		result = dos64_write(a->handle, buff, size);
		if (result <= 0) {
			__la_dos64_error(result < 0 ? result :
			    -DOS64_E_DISK_FULL);
			archive_set_error(&a->archive, errno, "Write failed");
			return (ARCHIVE_WARN);
		}
		buff += result;
		size -= (size_t)result;
		a->offset += result;
		a->handle_offset += result;
		a->total_bytes_written += result;
	}
	return ((ssize_t)(start_size - size));
}

static ssize_t
_archive_write_disk_data_block(struct archive *_a,
    const void *buff, size_t size, int64_t offset)
{
	struct archive_write_disk *a = (struct archive_write_disk *)_a;
	ssize_t r;

	archive_check_magic(&a->archive, ARCHIVE_WRITE_DISK_MAGIC,
	    ARCHIVE_STATE_DATA, "archive_write_data_block");

	a->offset = offset;
	r = write_data_block(a, buff, size);
	if (r < ARCHIVE_OK)
		return (r);
	if ((size_t)r < size) {
		archive_set_error(&a->archive, 0,
		    "Write request too large");
		return (ARCHIVE_WARN);
	}
#if ARCHIVE_VERSION_NUMBER < 3999000
	return (ARCHIVE_OK);
#else
	return (size);
#endif
}

static ssize_t
_archive_write_disk_data(struct archive *_a, const void *buff, size_t size)
{
	struct archive_write_disk *a = (struct archive_write_disk *)_a;

	archive_check_magic(&a->archive, ARCHIVE_WRITE_DISK_MAGIC,
	    ARCHIVE_STATE_DATA, "archive_write_data");

	return (write_data_block(a, buff, size));
}

static int
_archive_write_disk_finish_entry(struct archive *_a)
{
	struct archive_write_disk *a = (struct archive_write_disk *)_a;
	dos64_time created, modified, accessed;
	struct archive_entry *entry = a->entry;
	int64_t result;
	int ret = ARCHIVE_OK;
	unsigned attributes;

	archive_check_magic(&a->archive, ARCHIVE_WRITE_DISK_MAGIC,
	    ARCHIVE_STATE_HEADER | ARCHIVE_STATE_DATA,
	    "archive_write_finish_entry");
	if (a->archive.state & ARCHIVE_STATE_HEADER)
		return (ARCHIVE_OK);
	archive_clear_error(&a->archive);

	if (a->handle < 0) {
		a->archive.state = ARCHIVE_STATE_HEADER;
		return (ARCHIVE_OK);
	}

	/* A file whose last blocks were holes ends where its size says. */
	if (a->filesize > 0 && a->handle_offset < a->filesize &&
	    dos64_seek(a->handle, 0, DOS64_SEEK_END) < a->filesize) {
		static const char zero = 0;

		if (dos64_seek(a->handle, a->filesize - 1,
		    DOS64_SEEK_SET) < 0 ||
		    dos64_write(a->handle, &zero, 1) != 1) {
			archive_set_error(&a->archive, EIO,
			    "Can't extend '%s'", a->name.s);
			ret = ARCHIVE_WARN;
		}
	}
	result = dos64_close(a->handle);
	a->handle = -1;
	if (result < 0)
		ret = set_dos64_error(a, result, "Can't close", a->name.s);

	if (a->temp.length > 0) {
		/* ARCHIVE_EXTRACT_SAFE_WRITES: the new file replaces it. */
		dos64_set_attributes(a->name.s, 0);
		dos64_delete(a->name.s);
		result = dos64_rename(a->temp.s, a->name.s);
		if (result < 0) {
			ret = set_dos64_error(a, result, "Can't rename to",
			    a->name.s);
			dos64_delete(a->temp.s);
		}
		archive_string_empty(&a->temp);
	}

	/* Times are set once the file is closed, as closing sets them. */
	if ((a->flags & ARCHIVE_EXTRACT_TIME) &&
	    (archive_entry_mtime_is_set(entry) ||
	    archive_entry_atime_is_set(entry) ||
	    archive_entry_birthtime_is_set(entry))) {
		memset(&created, 0, sizeof(created));
		memset(&accessed, 0, sizeof(accessed));
		if (archive_entry_mtime_is_set(entry))
			time_of(archive_entry_mtime(entry),
			    archive_entry_mtime_nsec(entry), &modified);
		else
			time_of(a->start_time, 0, &modified);
		if (archive_entry_atime_is_set(entry))
			time_of(archive_entry_atime(entry),
			    archive_entry_atime_nsec(entry), &accessed);
		if (archive_entry_birthtime_is_set(entry))
			time_of(archive_entry_birthtime(entry),
			    archive_entry_birthtime_nsec(entry), &created);
		result = dos64_set_times(a->name.s,
		    created.year ? &created : NULL, &modified,
		    accessed.year ? &accessed : NULL);
		if (result < 0 && ret == ARCHIVE_OK) {
			__la_dos64_error(result);
			archive_set_error(&a->archive, errno,
			    "Can't restore time");
			ret = ARCHIVE_WARN;
		}
	}

	attributes = attributes_of(a);
	if (attributes != 0) {
		result = dos64_set_attributes(a->name.s,
		    attributes | DOS64_ATTR_ARCHIVE);
		if (result < 0 && ret == ARCHIVE_OK) {
			__la_dos64_error(result);
			archive_set_error(&a->archive, errno,
			    "Can't set attributes");
			ret = ARCHIVE_WARN;
		}
	}

	a->archive.state = ARCHIVE_STATE_HEADER;
	return (ret);
}

static int
_archive_write_disk_close(struct archive *_a)
{
	struct archive_write_disk *a = (struct archive_write_disk *)_a;
	struct fixup_entry *fe, *next;
	int ret;

	archive_check_magic(&a->archive, ARCHIVE_WRITE_DISK_MAGIC,
	    ARCHIVE_STATE_HEADER | ARCHIVE_STATE_DATA,
	    "archive_write_disk_close");
	ret = _archive_write_disk_finish_entry(&a->archive);

	/* The last directory made first, so its parent's times follow. */
	for (fe = a->fixup_list; fe != NULL; fe = next) {
		next = fe->next;
		if (fe->times_set)
			dos64_set_times(fe->name,
			    fe->created.year ? &fe->created : NULL,
			    &fe->modified,
			    fe->accessed.year ? &fe->accessed : NULL);
		free(fe->name);
		free(fe);
	}
	a->fixup_list = NULL;
	a->archive.state = ARCHIVE_STATE_CLOSED;
	return (ret);
}

static int
_archive_write_disk_free(struct archive *_a)
{
	struct archive_write_disk *a;
	int ret;

	if (_a == NULL)
		return (ARCHIVE_OK);
	archive_check_magic(_a, ARCHIVE_WRITE_DISK_MAGIC,
	    ARCHIVE_STATE_ANY | ARCHIVE_STATE_FATAL, "archive_write_disk_free");
	a = (struct archive_write_disk *)_a;
	ret = _archive_write_disk_close(&a->archive);
	archive_write_disk_set_group_lookup(&a->archive, NULL, NULL, NULL);
	archive_write_disk_set_user_lookup(&a->archive, NULL, NULL, NULL);
	archive_entry_free(a->entry);
	archive_string_free(&a->name);
	archive_string_free(&a->temp);
	archive_string_free(&a->archive.error_string);
	a->archive.magic = 0;
	__archive_clean(&a->archive);
	free(a);
	return (ret);
}

int
archive_write_disk_set_acls(struct archive *a, int fd, const char *name,
    struct archive_acl *abstract_acl, __LA_MODE_T mode)
{
	/* DOS has no access control lists. */
	(void)a; (void)fd; (void)name; (void)abstract_acl; (void)mode;
	return (ARCHIVE_OK);
}

#endif /* __DOS64__ */