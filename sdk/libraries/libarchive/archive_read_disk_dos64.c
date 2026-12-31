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
 * DOS64: archive_read_disk on DOS64's API. Directories are walked with
 * DOS64's find calls, and the root may be a wildcard pattern, as DOS programs
 * take them. DOS has no links, owners or devices: every entry is a regular
 * file or a directory, owned by user and group 0, and its DOS attributes are
 * its file flags (rdonly, hidden, system). Programs (.COM, .EXE, .BAT, .BTM)
 * are marked executable.
 */

#include "archive_platform.h"

#if defined(__DOS64__)

#include <stdlib.h>
#include <string.h>

#include "archive.h"
#include "archive_entry.h"
#include "archive_private.h"
#include "archive_read_disk_private.h"
#include "archive_string.h"

#define	FIND_ATTRIBUTES	(DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | \
			 DOS64_ATTR_DIRECTORY)
#define	BUFFER_SIZE	(64 * 1024)

/* A directory being walked, or the root's pattern. */
struct tree_level {
	struct tree_level	*parent;
	struct archive_string	 prefix;	/* Joined to the names found. */
	struct archive_string	 pattern;	/* For dos64_find_first(). */
	int64_t			 search;	/* -1 until it is started. */
};

struct tree {
	struct archive_string	 root;
	char			 separator;	/* The root's, '/' or '\\'. */
	int			 root_wild;
	int			 root_done;
	struct tree_level	*stack;
	int			 depth;

	/* The entry last given. */
	struct archive_string	 path;
	dos64_file_info		 info;
	int			 descend;	/* A directory not entered. */

	/* Its data. */
	int64_t			 handle;
	int64_t			 offset;
	int64_t			 remaining;
	char			*buffer;
};

static int	_archive_read_free(struct archive *);
static int	_archive_read_close(struct archive *);
static int	_archive_read_data_block(struct archive *, const void **,
		    size_t *, int64_t *);
static int	_archive_read_next_header(struct archive *,
		    struct archive_entry **);
static int	_archive_read_next_header2(struct archive *,
		    struct archive_entry *);

static const struct archive_vtable
archive_read_disk_vtable = {
	.archive_free = _archive_read_free,
	.archive_close = _archive_read_close,
	.archive_read_data_block = _archive_read_data_block,
	.archive_read_next_header = _archive_read_next_header,
	.archive_read_next_header2 = _archive_read_next_header2,
};

static const char *
trivial_lookup_name(void *private_data, int64_t id)
{
	(void)private_data; /* UNUSED */
	(void)id; /* UNUSED */
	return (NULL);
}

const char *
archive_read_disk_gname(struct archive *_a, la_int64_t gid)
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;
	if (ARCHIVE_OK != __archive_check_magic(_a, ARCHIVE_READ_DISK_MAGIC,
		ARCHIVE_STATE_ANY, "archive_read_disk_gname"))
		return (NULL);
	if (a->lookup_gname == NULL)
		return (NULL);
	return ((*a->lookup_gname)(a->lookup_gname_data, gid));
}

const char *
archive_read_disk_uname(struct archive *_a, la_int64_t uid)
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;
	if (ARCHIVE_OK != __archive_check_magic(_a, ARCHIVE_READ_DISK_MAGIC,
		ARCHIVE_STATE_ANY, "archive_read_disk_uname"))
		return (NULL);
	if (a->lookup_uname == NULL)
		return (NULL);
	return ((*a->lookup_uname)(a->lookup_uname_data, uid));
}

int
archive_read_disk_set_gname_lookup(struct archive *_a,
    void *private_data,
    const char * (*lookup_gname)(void *private, la_int64_t gid),
    void (*cleanup_gname)(void *private))
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;
	archive_check_magic(&a->archive, ARCHIVE_READ_DISK_MAGIC,
	    ARCHIVE_STATE_ANY, "archive_read_disk_set_gname_lookup");

	if (a->cleanup_gname != NULL && a->lookup_gname_data != NULL)
		(a->cleanup_gname)(a->lookup_gname_data);

	a->lookup_gname = lookup_gname;
	a->cleanup_gname = cleanup_gname;
	a->lookup_gname_data = private_data;
	return (ARCHIVE_OK);
}

int
archive_read_disk_set_uname_lookup(struct archive *_a,
    void *private_data,
    const char * (*lookup_uname)(void *private, la_int64_t uid),
    void (*cleanup_uname)(void *private))
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;
	archive_check_magic(&a->archive, ARCHIVE_READ_DISK_MAGIC,
	    ARCHIVE_STATE_ANY, "archive_read_disk_set_uname_lookup");

	if (a->cleanup_uname != NULL && a->lookup_uname_data != NULL)
		(a->cleanup_uname)(a->lookup_uname_data);

	a->lookup_uname = lookup_uname;
	a->cleanup_uname = cleanup_uname;
	a->lookup_uname_data = private_data;
	return (ARCHIVE_OK);
}

struct archive *
archive_read_disk_new(void)
{
	struct archive_read_disk *a;

	a = calloc(1, sizeof(*a));
	if (a == NULL)
		return (NULL);
	a->archive.magic = ARCHIVE_READ_DISK_MAGIC;
	a->archive.state = ARCHIVE_STATE_NEW;
	a->archive.vtable = &archive_read_disk_vtable;
	a->entry = archive_entry_new2(&a->archive);
	if (a->entry == NULL) {
		free(a);
		return (NULL);
	}
	a->lookup_uname = trivial_lookup_name;
	a->lookup_gname = trivial_lookup_name;
	a->symlink_mode = 'P';
	return (&a->archive);
}

/*
 * The walk.
 */

static void
tree_close_entry(struct tree *t)
{
	if (t->handle >= 0) {
		dos64_close(t->handle);
		t->handle = -1;
	}
}

static void
tree_pop(struct tree *t)
{
	struct tree_level *level = t->stack;

	if (level->search >= 0)
		dos64_find_close(level->search);
	archive_string_free(&level->prefix);
	archive_string_free(&level->pattern);
	t->stack = level->parent;
	t->depth--;
	free(level);
}

static void
tree_close(struct tree *t)
{
	if (t == NULL)
		return;
	tree_close_entry(t);
	while (t->stack != NULL)
		tree_pop(t);
}

static void
tree_free(struct tree *t)
{
	if (t == NULL)
		return;
	tree_close(t);
	archive_string_free(&t->root);
	archive_string_free(&t->path);
	free(t->buffer);
	free(t);
}

/* Walks @p pattern, joining the names found to @p prefix. */
static int
tree_push(struct tree *t, const char *prefix, size_t prefix_length,
    const char *pattern)
{
	struct tree_level *level = calloc(1, sizeof(*level));

	if (level == NULL)
		return (-1);
	archive_string_init(&level->prefix);
	archive_string_init(&level->pattern);
	archive_strncpy(&level->prefix, prefix, prefix_length);
	archive_strcpy(&level->pattern, pattern);
	level->search = -1;
	level->parent = t->stack;
	t->stack = level;
	t->depth++;
	return (0);
}

static struct tree *
tree_open(const char *path)
{
	struct tree *t = calloc(1, sizeof(*t));
	const char *name;
	size_t length;

	if (t == NULL)
		return (NULL);
	archive_string_init(&t->root);
	archive_string_init(&t->path);
	t->handle = -1;
	t->separator = (strchr(path, '\\') != NULL &&
	    strchr(path, '/') == NULL) ? '\\' : '/';

	/* "DIR/" is "DIR", but "/" and "C:\" stay. */
	length = strlen(path);
	while (length > 1 && (path[length - 1] == '/' ||
	    path[length - 1] == '\\') &&
	    !(length == 3 && path[1] == ':'))
		length--;
	archive_strncpy(&t->root, path, length);

	if (strpbrk(t->root.s, "*?") != NULL) {
		/* A pattern: the names it matches, in its directory. */
		name = t->root.s + strlen(t->root.s);
		while (name > t->root.s && name[-1] != '/' &&
		    name[-1] != '\\' && name[-1] != ':')
			name--;
		t->root_wild = 1;
		t->root_done = 1;
		if (tree_push(t, t->root.s, name - t->root.s,
		    t->root.s) != 0) {
			tree_free(t);
			return (NULL);
		}
	}
	return (t);
}

/* Gives 1 with the next entry in t->path and t->info, 0 at the end. */
static int
tree_next(struct archive_read_disk *a, struct tree *t)
{
	dos64_find_data data;
	struct tree_level *level;
	int64_t result;

	if (!t->root_done) {
		t->root_done = 1;
		archive_strcpy(&t->path, t->root.s);
		result = dos64_get_info(t->root.s, &t->info);
		if (result < 0) {
			__la_dos64_error(result);
			archive_set_error(&a->archive, errno,
			    "%s: Cannot stat", t->root.s);
			return (-1);
		}
		return (1);
	}

	while ((level = t->stack) != NULL) {
		if (level->search < 0) {
			result = dos64_find_first(level->pattern.s,
			    FIND_ATTRIBUTES, &data);
			if (result >= 0)
				level->search = result;
		} else
			result = dos64_find_next(level->search, &data);

		if (result < 0) {
			if (result != -DOS64_E_NO_MORE_FILES &&
			    result != -DOS64_E_FILE_NOT_FOUND) {
				__la_dos64_error(result);
				archive_set_error(&a->archive, errno,
				    "%s: Couldn't visit directory",
				    level->pattern.s);
				tree_pop(t);
				return (-1);
			}
			tree_pop(t);
			continue;
		}
		if (strcmp(data.name, ".") == 0 ||
		    strcmp(data.name, "..") == 0)
			continue;
		archive_string_copy(&t->path, &level->prefix);
		archive_strcat(&t->path, data.name);
		t->info = data.info;
		return (1);
	}
	return (0);
}

/* What DOS64 knows of a file, as an entry. */
static void
entry_from_info(struct archive_read_disk *a, struct archive_entry *entry,
    const dos64_file_info *info, const char *path)
{
	const char *dot;
	mode_t mode;

	if (info->attributes & DOS64_ATTR_DIRECTORY) {
		archive_entry_set_filetype(entry, AE_IFDIR);
		/* Some formats, such as cpio, ask for every entry's size. */
		archive_entry_set_size(entry, 0);
		mode = 0755;
	} else {
		archive_entry_set_filetype(entry, AE_IFREG);
		archive_entry_set_size(entry, (la_int64_t)info->size);
		mode = 0644;
		dot = strrchr(path, '.');
		if (dot != NULL && strpbrk(dot, "/\\") == NULL &&
		    (dos64_stricmp(dot, ".COM") == 0 ||
		    dos64_stricmp(dot, ".EXE") == 0 ||
		    dos64_stricmp(dot, ".BAT") == 0 ||
		    dos64_stricmp(dot, ".BTM") == 0))
			mode |= 0111;
	}
	if (info->attributes & DOS64_ATTR_READ_ONLY)
		mode &= ~0222;
	archive_entry_set_perm(entry, mode);
	archive_entry_set_nlink(entry, 1);
	archive_entry_set_dev(entry, info->drive);
	archive_entry_set_ino64(entry, 0);
	archive_entry_set_uid(entry, 0);
	archive_entry_set_gid(entry, 0);
	archive_entry_set_mtime(entry, __la_dos64_time(&info->modified),
	    info->modified.hundredths * 10000000L);
	archive_entry_set_ctime(entry, __la_dos64_time(&info->modified),
	    info->modified.hundredths * 10000000L);
	if (info->accessed.year != 0)
		archive_entry_set_atime(entry,
		    __la_dos64_time(&info->accessed), 0);
	if (info->created.year != 0)
		archive_entry_set_birthtime(entry,
		    __la_dos64_time(&info->created),
		    info->created.hundredths * 10000000L);
	if ((a->flags & ARCHIVE_READDISK_NO_FFLAGS) == 0 &&
	    (info->attributes & (DOS64_ATTR_READ_ONLY | DOS64_ATTR_HIDDEN |
	    DOS64_ATTR_SYSTEM)) != 0)
		archive_entry_set_fflags(entry, info->attributes &
		    (DOS64_ATTR_READ_ONLY | DOS64_ATTR_HIDDEN |
		    DOS64_ATTR_SYSTEM), 0);
}

static int
excluded(struct archive_read_disk *a, struct archive_entry *entry,
    int (*test)(struct archive *, struct archive_entry *))
{
	int r;

	if (a->matching == NULL)
		return (0);
	r = test(a->matching, entry);
	if (r < 0) {
		archive_set_error(&(a->archive), archive_errno(a->matching),
		    "%s", archive_error_string(a->matching));
		return (r);
	}
	if (r && a->excluded_cb_func)
		a->excluded_cb_func(&(a->archive), a->excluded_cb_data, entry);
	return (r);
}

static void
set_names(struct archive_read_disk *a, struct archive_entry *entry)
{
	const char *name;

	name = archive_read_disk_uname(&(a->archive),
	    archive_entry_uid(entry));
	if (name != NULL)
		archive_entry_copy_uname(entry, name);
	name = archive_read_disk_gname(&(a->archive),
	    archive_entry_gid(entry));
	if (name != NULL)
		archive_entry_copy_gname(entry, name);
}

static int
next_entry(struct archive_read_disk *a, struct tree *t,
    struct archive_entry *entry)
{
	int r;

	t->descend = 0;
	r = tree_next(a, t);
	if (r < 0)
		return (ARCHIVE_FAILED);
	if (r == 0)
		return (ARCHIVE_EOF);

	archive_entry_copy_pathname(entry, t->path.s);
	r = excluded(a, entry, archive_match_path_excluded);
	if (r != 0)
		return (r < 0 ? r : ARCHIVE_RETRY);

	entry_from_info(a, entry, &t->info, t->path.s);
	t->descend = (t->info.attributes & DOS64_ATTR_DIRECTORY) != 0;

	r = excluded(a, entry, archive_match_time_excluded);
	if (r != 0)
		return (r < 0 ? r : ARCHIVE_RETRY);
	set_names(a, entry);
	r = excluded(a, entry, archive_match_owner_excluded);
	if (r != 0)
		return (r < 0 ? r : ARCHIVE_RETRY);

	if (a->metadata_filter_func &&
	    !a->metadata_filter_func(&(a->archive),
	    a->metadata_filter_data, entry))
		return (ARCHIVE_RETRY);

	archive_entry_copy_sourcepath(entry, t->path.s);
	return (ARCHIVE_OK);
}

static int
_archive_read_next_header(struct archive *_a, struct archive_entry **entryp)
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;
	int ret;

	*entryp = NULL;
	ret = _archive_read_next_header2(_a, a->entry);
	*entryp = a->entry;
	return (ret);
}

static int
_archive_read_next_header2(struct archive *_a, struct archive_entry *entry)
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;
	struct tree *t;
	int64_t handle;
	int r;

	archive_check_magic(_a, ARCHIVE_READ_DISK_MAGIC,
	    ARCHIVE_STATE_HEADER | ARCHIVE_STATE_DATA,
	    "archive_read_next_header2");

	t = a->tree;
	tree_close_entry(t);
	archive_entry_clear(entry);

	while ((r = next_entry(a, t, entry)) == ARCHIVE_RETRY)
		archive_entry_clear(entry);

	switch (r) {
	case ARCHIVE_EOF:
		a->archive.state = ARCHIVE_STATE_EOF;
		break;
	case ARCHIVE_OK:
	case ARCHIVE_WARN:
		t->offset = 0;
		t->remaining = 0;
		if (archive_entry_filetype(entry) == AE_IFREG &&
		    archive_entry_size(entry) > 0) {
			handle = dos64_open(t->path.s, DOS64_OPEN_READ, 0);
			if (handle < 0) {
				__la_dos64_error(handle);
				archive_set_error(&a->archive, errno,
				    "Couldn't open %s", t->path.s);
				return (ARCHIVE_FAILED);
			}
			t->handle = handle;
			t->remaining = archive_entry_size(entry);
		}
		a->archive.state = ARCHIVE_STATE_DATA;
		break;
	case ARCHIVE_FATAL:
		a->archive.state = ARCHIVE_STATE_FATAL;
		break;
	}

	__archive_reset_read_data(&a->archive);
	return (r);
}

static int
_archive_read_data_block(struct archive *_a, const void **buff,
    size_t *size, int64_t *offset)
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;
	struct tree *t = a->tree;
	int64_t bytes;

	archive_check_magic(_a, ARCHIVE_READ_DISK_MAGIC, ARCHIVE_STATE_DATA,
	    "archive_read_data_block");

	*buff = NULL;
	*size = 0;
	*offset = t->offset;
	if (t->handle < 0 || t->remaining <= 0) {
		tree_close_entry(t);
		return (ARCHIVE_EOF);
	}
	if (t->buffer == NULL) {
		t->buffer = malloc(BUFFER_SIZE);
		if (t->buffer == NULL) {
			archive_set_error(&a->archive, ENOMEM,
			    "Couldn't allocate memory");
			a->archive.state = ARCHIVE_STATE_FATAL;
			return (ARCHIVE_FATAL);
		}
	}
	bytes = dos64_read(t->handle, t->buffer,
	    t->remaining < BUFFER_SIZE ? (size_t)t->remaining : BUFFER_SIZE);
	if (bytes < 0) {
		__la_dos64_error(bytes);
		archive_set_error(&a->archive, errno, "%s: Couldn't read",
		    t->path.s);
		tree_close_entry(t);
		a->archive.state = ARCHIVE_STATE_FATAL;
		return (ARCHIVE_FATAL);
	}
	if (bytes == 0) {
		/* The file shrank since it was found. */
		tree_close_entry(t);
		t->remaining = 0;
		return (ARCHIVE_EOF);
	}
	*buff = t->buffer;
	*size = (size_t)bytes;
	t->offset += bytes;
	t->remaining -= bytes;
	return (ARCHIVE_OK);
}

static int
_archive_read_free(struct archive *_a)
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;
	int r;

	if (_a == NULL)
		return (ARCHIVE_OK);
	archive_check_magic(_a, ARCHIVE_READ_DISK_MAGIC,
	    ARCHIVE_STATE_ANY | ARCHIVE_STATE_FATAL, "archive_read_free");

	if (a->archive.state != ARCHIVE_STATE_CLOSED)
		r = _archive_read_close(&a->archive);
	else
		r = ARCHIVE_OK;

	tree_free(a->tree);
	if (a->cleanup_gname != NULL && a->lookup_gname_data != NULL)
		(a->cleanup_gname)(a->lookup_gname_data);
	if (a->cleanup_uname != NULL && a->lookup_uname_data != NULL)
		(a->cleanup_uname)(a->lookup_uname_data);
	archive_string_free(&a->archive.error_string);
	archive_entry_free(a->entry);
	a->archive.magic = 0;
	free(a);
	return (r);
}

static int
_archive_read_close(struct archive *_a)
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;

	archive_check_magic(_a, ARCHIVE_READ_DISK_MAGIC,
	    ARCHIVE_STATE_ANY | ARCHIVE_STATE_FATAL, "archive_read_close");

	if (a->archive.state != ARCHIVE_STATE_FATAL)
		a->archive.state = ARCHIVE_STATE_CLOSED;
	tree_close(a->tree);
	return (ARCHIVE_OK);
}

/* DOS has no links: the three modes are the same. */
int
archive_read_disk_set_symlink_logical(struct archive *_a)
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;
	archive_check_magic(_a, ARCHIVE_READ_DISK_MAGIC,
	    ARCHIVE_STATE_ANY, "archive_read_disk_set_symlink_logical");
	a->symlink_mode = 'L';
	a->follow_symlinks = 1;
	return (ARCHIVE_OK);
}

int
archive_read_disk_set_symlink_physical(struct archive *_a)
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;
	archive_check_magic(_a, ARCHIVE_READ_DISK_MAGIC,
	    ARCHIVE_STATE_ANY, "archive_read_disk_set_symlink_physical");
	a->symlink_mode = 'P';
	a->follow_symlinks = 0;
	return (ARCHIVE_OK);
}

int
archive_read_disk_set_symlink_hybrid(struct archive *_a)
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;
	archive_check_magic(_a, ARCHIVE_READ_DISK_MAGIC,
	    ARCHIVE_STATE_ANY, "archive_read_disk_set_symlink_hybrid");
	a->symlink_mode = 'H';
	a->follow_symlinks = 1;
	return (ARCHIVE_OK);
}

int
archive_read_disk_set_atime_restored(struct archive *_a)
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;
	archive_check_magic(_a, ARCHIVE_READ_DISK_MAGIC,
	    ARCHIVE_STATE_ANY, "archive_read_disk_restore_atime");
	/* DOS64 leaves a file's access date alone when it is read. */
	a->flags |= ARCHIVE_READDISK_RESTORE_ATIME;
	return (ARCHIVE_OK);
}

int
archive_read_disk_set_behavior(struct archive *_a, int flags)
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;

	archive_check_magic(_a, ARCHIVE_READ_DISK_MAGIC,
	    ARCHIVE_STATE_ANY, "archive_read_disk_honor_nodump");
	a->flags = flags;
	return (ARCHIVE_OK);
}

int
archive_read_disk_set_matching(struct archive *_a, struct archive *_ma,
    void (*_excluded_func)(struct archive *, void *, struct archive_entry *),
    void *_client_data)
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;
	archive_check_magic(_a, ARCHIVE_READ_DISK_MAGIC,
	    ARCHIVE_STATE_ANY, "archive_read_disk_set_matching");
	a->matching = _ma;
	a->excluded_cb_func = _excluded_func;
	a->excluded_cb_data = _client_data;
	return (ARCHIVE_OK);
}

int
archive_read_disk_set_metadata_filter_callback(struct archive *_a,
    int (*_metadata_filter_func)(struct archive *, void *,
    struct archive_entry *), void *_client_data)
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;

	archive_check_magic(_a, ARCHIVE_READ_DISK_MAGIC, ARCHIVE_STATE_ANY,
	    "archive_read_disk_set_metadata_filter_callback");
	a->metadata_filter_func = _metadata_filter_func;
	a->metadata_filter_data = _client_data;
	return (ARCHIVE_OK);
}

int
archive_read_disk_can_descend(struct archive *_a)
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;

	archive_check_magic(_a, ARCHIVE_READ_DISK_MAGIC,
	    ARCHIVE_STATE_HEADER | ARCHIVE_STATE_DATA,
	    "archive_read_disk_can_descend");
	return (a->tree->descend);
}

int
archive_read_disk_descend(struct archive *_a)
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;
	struct tree *t = a->tree;
	struct archive_string prefix, pattern;
	int r;

	archive_check_magic(_a, ARCHIVE_READ_DISK_MAGIC,
	    ARCHIVE_STATE_HEADER | ARCHIVE_STATE_DATA,
	    "archive_read_disk_descend");

	if (!t->descend)
		return (ARCHIVE_OK);
	t->descend = 0;

	/* The directory's names are joined to its path. */
	archive_string_init(&prefix);
	archive_string_init(&pattern);
	archive_string_copy(&prefix, &t->path);
	if (prefix.length > 0 && prefix.s[prefix.length - 1] != '/' &&
	    prefix.s[prefix.length - 1] != '\\' &&
	    prefix.s[prefix.length - 1] != ':')
		archive_strappend_char(&prefix, t->separator);
	archive_string_copy(&pattern, &prefix);
	archive_strappend_char(&pattern, '*');
	r = tree_push(t, prefix.s, prefix.length, pattern.s);
	archive_string_free(&prefix);
	archive_string_free(&pattern);
	if (r != 0) {
		archive_set_error(&a->archive, ENOMEM,
		    "Can't allocate directory traversal data");
		a->archive.state = ARCHIVE_STATE_FATAL;
		return (ARCHIVE_FATAL);
	}
	return (ARCHIVE_OK);
}

int
archive_read_disk_open(struct archive *_a, const char *pathname)
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;

	archive_check_magic(_a, ARCHIVE_READ_DISK_MAGIC,
	    ARCHIVE_STATE_NEW | ARCHIVE_STATE_CLOSED,
	    "archive_read_disk_open");
	archive_clear_error(&a->archive);

	tree_free(a->tree);
	a->tree = tree_open(pathname);
	if (a->tree == NULL) {
		archive_set_error(&a->archive, ENOMEM,
		    "Can't allocate directory traversal data");
		a->archive.state = ARCHIVE_STATE_FATAL;
		return (ARCHIVE_FATAL);
	}
	a->archive.state = ARCHIVE_STATE_HEADER;
	return (ARCHIVE_OK);
}

int
archive_read_disk_open_w(struct archive *_a, const wchar_t *pathname)
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;
	struct archive_string path;
	int r;

	archive_check_magic(_a, ARCHIVE_READ_DISK_MAGIC,
	    ARCHIVE_STATE_NEW | ARCHIVE_STATE_CLOSED,
	    "archive_read_disk_open_w");

	archive_string_init(&path);
	if (archive_string_append_from_wcs(&path, pathname,
	    wcslen(pathname)) != 0) {
		archive_set_error(&a->archive, ARCHIVE_ERRNO_MISC,
		    "Can't convert a path to a char string");
		a->archive.state = ARCHIVE_STATE_FATAL;
		r = ARCHIVE_FATAL;
	} else
		r = archive_read_disk_open(_a, path.s);
	archive_string_free(&path);
	return (r);
}

/* Each drive is a file system. */
int
archive_read_disk_current_filesystem(struct archive *_a)
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;

	archive_check_magic(_a, ARCHIVE_READ_DISK_MAGIC, ARCHIVE_STATE_DATA,
	    "archive_read_disk_current_filesystem");
	return (a->tree->info.drive);
}

int
archive_read_disk_current_filesystem_is_synthetic(struct archive *_a)
{
	archive_check_magic(_a, ARCHIVE_READ_DISK_MAGIC, ARCHIVE_STATE_DATA,
	    "archive_read_disk_current_filesystem");
	return (0);
}

int
archive_read_disk_current_filesystem_is_remote(struct archive *_a)
{
	archive_check_magic(_a, ARCHIVE_READ_DISK_MAGIC, ARCHIVE_STATE_DATA,
	    "archive_read_disk_current_filesystem");
	return (0);
}

int
archive_read_disk_entry_from_file(struct archive *_a,
    struct archive_entry *entry, int fd, const struct stat *st)
{
	struct archive_read_disk *a = (struct archive_read_disk *)_a;
	dos64_file_info info;
	const char *path;
	int64_t result;

	archive_clear_error(_a);
	path = archive_entry_sourcepath(entry);
	if (path == NULL)
		path = archive_entry_pathname(entry);

	if (st != NULL) {
		/* DOS64 has no struct stat, so nobody has one to give. */
		archive_set_error(&a->archive, ARCHIVE_ERRNO_PROGRAMMER,
		    "DOS64 has no struct stat: give NULL");
		return (ARCHIVE_FAILED);
	}
	if (fd >= 0)
		result = dos64_handle_info(fd, &info);
	else if (path != NULL)
		result = dos64_get_info(path, &info);
	else
		result = -DOS64_E_INVALID_PARAMETER;
	if (result < 0) {
		__la_dos64_error(result);
		archive_set_error(&a->archive, errno, "Can't read %s",
		    path == NULL ? "" : path);
		return (ARCHIVE_FAILED);
	}
	entry_from_info(a, entry, &info, path == NULL ? "" : path);
	set_names(a, entry);
	return (ARCHIVE_OK);
}

#endif /* __DOS64__ */