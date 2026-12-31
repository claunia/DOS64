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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file selector.h
 * @brief The host's file selector: the pure path and pattern logic (D402).
 *
 * Pure logic, with no lib/sapphire types and no syscalls, so the host unit tests exercise it
 * (D343). selector_scan.c holds the directory scan, which needs dos64_find_*, and is left out of
 * the host tests. The selector itself is the host's modal dialog (host.c's host_file_selector):
 * a directory field, the directory's entries in a list, and OK and Cancel buttons, as GEM's.
 */

#ifndef DOS64_SAPPHIRE_SELECTOR_H
#define DOS64_SAPPHIRE_SELECTOR_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SELECTOR_MAX_ENTRIES 256  ///< The most entries one directory shows.
#define SELECTOR_NAME_MAX 256     ///< An entry name's longest length, with the terminator; longer names are cut.

/** One entry of the selector's list: its name and whether it is a directory. */
typedef struct
{
    char name[SELECTOR_NAME_MAX];
    bool is_dir;
} selector_entry;

/**
 * Whether @p name matches the DOS wildcard @p pattern, without case: '*' is any run of characters,
 * '?' one character. A NULL or empty pattern, and "*.*", match every name.
 */
bool selector_name_matches(const char *pattern, const char *name);

/** Joins @p dir and @p name into @p out, with one backslash between them. */
void selector_join(const char *dir, const char *name, char *out, size_t size);

/**
 * Whether @p path goes through unchanged instead of joining it to a directory: it starts with a
 * backslash, or with a drive letter and a colon. A drive-qualified path ("C:FOO") is resolved by
 * the kernel against the drive's current directory.
 */
bool selector_path_is_absolute(const char *path);

/**
 * Copies @p path into @p out, dropping a trailing backslash but the root's ("C:\" and "\"
 * keep theirs), so paths compare and join consistently.
 */
void selector_normalize(const char *path, char *out, size_t size);

/**
 * The parent directory of @p path in @p out: "C:\A\B" gives "C:\A", "C:\A" gives "C:\", "\A"
 * gives "\". Returns false when @p path is a root ("C:\", "\", "C:") or has no parent.
 * @p path holds no trailing backslash but the root's, as selector_normalize() leaves it.
 */
bool selector_parent(const char *path, char *out, size_t size);

/** Whether @p path is a root: "C:", "C:\", or "\". */
bool selector_path_is_root(const char *path);

/**
 * Whether @p path, which names nothing that exists, can be the name of a file to make, as the user
 * types one to save under: its last part is a name, not empty, not "." or "..", and without the
 * wildcards '*' and '?'. Whether its directory exists is for the caller to find out.
 */
bool selector_names_new_file(const char *path);

/**
 * Whether @p path ends in a wildcard pattern, as the user types one to choose what the list shows: its last part
 * holds '*' or '?' and the rest none. The directory goes into @p dir, the root's keeping its backslash, and the
 * pattern into @p pattern.
 */
bool selector_split_filter(const char *path, char *dir, size_t dir_size, char *pattern, size_t pattern_size);

/** Sorts @p entries: directories first, then by name without case. */
void selector_sort(selector_entry *entries, int count);

/**
 * Scans @p dir into @p entries (up to @p max), keeping the directories and the files that match
 * @p pattern (NULL or empty: every file), unsorted. Returns the number found. Needs dos64_find_*
 * (selector_scan.c), so the host unit tests leave it out; the scan is verified in a booted VM.
 */
int selector_scan(const char *dir, const char *pattern, selector_entry *entries, int max);

#ifdef __cplusplus
}
#endif

#endif /* DOS64_SAPPHIRE_SELECTOR_H */
