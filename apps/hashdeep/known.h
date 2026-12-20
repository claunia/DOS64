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
 * @file known.h
 * @brief MD5DEEP's known hashes, from -k's files, and how a file compares with them.
 *
 * Makes no system call, so that the host's unit tests check it. Known files are hashdeep's format, whose header names
 * its columns, or md5deep's: a hash, two spaces (or a space and *) and a name, with or without the size before.
 */

#ifndef DOS64_HASHDEEP_KNOWN_H
#define DOS64_HASHDEEP_KNOWN_H

#include <stddef.h>
#include <stdint.h>

#include "hashes.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** A size md5deep's format does not give. */
#define KNOWN_NO_SIZE UINT64_MAX

    typedef struct
    {
        uint64_t size;
        char    *hash[HASH_COUNT];  ///< Lowercase hexadecimal text, NULL when the known file gave none.
        char    *name;
        int      used;  ///< A file matched it.
    } known_entry;

    typedef struct
    {
        known_entry *entries;
        size_t       count, capacity;
        unsigned     set;  ///< The algorithms the known files gave, as bits of 1 << hash_id.
    } known_set;

    void known_init(known_set *known);
    void known_free(known_set *known);

    /**
     * Adds the entries of a known file's text, @p length bytes: how many, or -1 when it is in neither format, or when
     * memory ran out.
     */
    long known_add_text(known_set *known, const char *text, size_t length);

    typedef enum
    {
        KNOWN_NONE,     ///< No hash of the file is known.
        KNOWN_PARTIAL,  ///< Some of its hashes are an entry's, or all but the size.
        KNOWN_MATCH,    ///< Every hash the file and an entry both have is the same, and the size when both have it.
    } known_result;

    /**
     * Finds a file, of @p size bytes and the hashes in @p hashes (empty for the algorithms not computed), among the
     * known: a match, preferring the entry of the same name; else a partial match. @p entry gets the entry, or NULL.
     */
    known_result known_find(const known_set *known, const char hashes[HASH_COUNT][HASH_TEXT], uint64_t size,
                            const char *name, known_entry **entry);

    /** Whether two names are the same file's, as DOS takes them: without regard to case, / and \\ alike. */
    int known_same_name(const char *a, const char *b);

#ifdef __cplusplus
}
#endif

#endif