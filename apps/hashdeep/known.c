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
 * @file known.c
 * @brief MD5DEEP's known hashes, from -k's files, and how a file compares with them.
 */

#include "known.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

void known_init(known_set *known) { memset(known, 0, sizeof(*known)); }

void known_free(known_set *known)
{
    for(size_t i = 0; i < known->count; i++)
    {
        for(int id = 0; id < HASH_COUNT; id++) free(known->entries[i].hash[id]);

        free(known->entries[i].name);
    }

    free(known->entries);
    known_init(known);
}

/** A copy of @p length bytes of @p text, lowercase when @p lower, or NULL. */
static char *copy(const char *text, size_t length, int lower)
{
    char *out = malloc(length + 1);

    if(!out) return NULL;

    for(size_t i = 0; i < length; i++) out[i] = lower ? (char)tolower((unsigned char)text[i]) : text[i];

    out[length] = 0;
    return out;
}

static int is_hex(const char *text, size_t length)
{
    for(size_t i = 0; i < length; i++)
        if(!isxdigit((unsigned char)text[i])) return 0;

    return length > 0;
}

/** A new entry at the set's end, zeroed, or NULL. */
static known_entry *add_entry(known_set *known)
{
    if(known->count == known->capacity)
    {
        size_t       capacity = known->capacity ? known->capacity * 2 : 64;
        known_entry *more     = realloc(known->entries, capacity * sizeof(*more));

        if(!more) return NULL;

        known->entries  = more;
        known->capacity = capacity;
    }

    known_entry *entry = &known->entries[known->count++];

    memset(entry, 0, sizeof(*entry));
    entry->size = KNOWN_NO_SIZE;
    return entry;
}

/** The algorithm whose hashes are @p length hexadecimal digits long, or HASH_COUNT. */
static hash_id by_length(size_t length)
{
    for(int id = 0; id < HASH_COUNT; id++)
        if(hash_length((hash_id)id) == length) return (hash_id)id;

    return HASH_COUNT;
}

/** hashdeep's columns: what each comma-separated field is, -1 for the size, HASH_COUNT for the name. */
typedef struct
{
    int count;
    int what[HASH_COUNT + 2];
} columns;

/** Reads hashdeep's header "%%%% size,md5,sha256,filename": false when it names something else. */
static int read_columns(const char *line, size_t length, columns *c)
{
    const char *end = line + length;

    c->count = 0;

    while(line < end && c->count < HASH_COUNT + 2)
    {
        const char *comma = memchr(line, ',', (size_t)(end - line));
        size_t      field = (size_t)((comma ? comma : end) - line);

        if(field == 4 && !strncmp(line, "size", 4))
            c->what[c->count++] = -1;
        else if(field == 8 && !strncmp(line, "filename", 8))
            c->what[c->count++] = HASH_COUNT;
        else
        {
            char     name[16];
            unsigned set;

            if(field >= sizeof(name)) return 0;

            memcpy(name, line, field);
            name[field] = 0;

            if(!hash_parse_list(name, &set)) return 0;

            c->what[c->count++] = __builtin_ctz(set);
        }

        line += field + (comma ? 1 : 0);
    }

    return c->count >= 2 && c->what[c->count - 1] == HASH_COUNT;
}

/** One line of hashdeep's format, as @p c says its columns: false when it is not one. */
static int read_hashdeep(known_set *known, const columns *c, const char *line, size_t length)
{
    const char  *end   = line + length;
    known_entry *entry = add_entry(known);

    if(!entry) return 0;

    for(int i = 0; i < c->count; i++)
    {
        // The name is the rest of the line, commas and all.
        const char *comma = i < c->count - 1 ? memchr(line, ',', (size_t)(end - line)) : NULL;
        size_t      field = (size_t)((comma ? comma : end) - line);

        if(i < c->count - 1 && !comma) return known->count--, 0;

        if(c->what[i] == -1)
        {
            char *stop;

            entry->size = strtoull(line, &stop, 10);

            if(stop != line + field) return known->count--, 0;
        }
        else if(c->what[i] == HASH_COUNT)
            entry->name = copy(line, field, 0);
        else
        {
            if(!is_hex(line, field) || field != hash_length((hash_id)c->what[i])) return known->count--, 0;

            entry->hash[c->what[i]] = copy(line, field, 1);
            known->set |= 1u << c->what[i];
        }

        line += field + 1;
    }

    return entry->name != NULL;
}

/**
 * The hash at @p line, of a known length, followed by two spaces or a space and *: the algorithm, its end in @p after,
 * or HASH_COUNT when there is none.
 */
static hash_id hash_at(const char *line, const char *end, const char **after)
{
    const char *hash = line;

    while(line < end && isxdigit((unsigned char)*line)) line++;

    hash_id id = by_length((size_t)(line - hash));

    if(id == HASH_COUNT || line + 2 > end || line[0] != ' ' || (line[1] != ' ' && line[1] != '*')) return HASH_COUNT;

    *after = line;
    return id;
}

/** One line of md5deep's format, "hash  name", with or without a size before: false when it is not one. */
static int read_md5deep(known_set *known, const char *line, size_t length)
{
    const char *end  = line + length;
    uint64_t    size = KNOWN_NO_SIZE;
    const char *after;

    while(line < end && *line == ' ') line++;

    // md5deep -z puts the size first, right aligned: a number, two spaces, and a hash that is followed as one is.
    const char *digits = line, *number_end = line;

    while(number_end < end && isdigit((unsigned char)*number_end)) number_end++;

    if(number_end > digits && number_end + 2 < end && number_end[0] == ' ' && number_end[1] == ' ' &&
       hash_at(number_end + 2, end, &after) != HASH_COUNT)
    {
        size = strtoull(digits, NULL, 10);
        line = number_end + 2;
    }

    const char *hash = line;
    hash_id     id   = hash_at(line, end, &after);

    if(id == HASH_COUNT) return 0;

    known_entry *entry = add_entry(known);

    if(!entry) return 0;

    entry->size     = size;
    entry->hash[id] = copy(hash, (size_t)(after - hash), 1);
    entry->name     = copy(after + 2, (size_t)(end - after - 2), 0);
    known->set |= 1u << id;
    return entry->name != NULL && entry->hash[id] != NULL;
}

long known_add_text(known_set *known, const char *text, size_t length)
{
    const char *end   = text + length;
    columns     c     = {0};
    int         deep  = 0;
    long        added = 0;

    while(text < end)
    {
        const char *newline = memchr(text, '\n', (size_t)(end - text));
        size_t      line    = (size_t)((newline ? newline : end) - text);
        size_t      next    = line + (newline ? 1 : 0);

        if(line && text[line - 1] == '\r') line--;

        if(!line || (line >= 2 && text[0] == '#' && text[1] == '#'))
            ;
        else if(line >= 5 && !strncmp(text, "%%%% ", 5))
        {
            // The version line, then the columns.
            if(!strncmp(text + 5, "HASHDEEP", 8))
                deep = 1;
            else if(!read_columns(text + 5, line - 5, &c))
                return -1;
        }
        else if(deep && c.count)
        {
            if(!read_hashdeep(known, &c, text, line)) return -1;

            added++;
        }
        else if(!deep)
        {
            if(!read_md5deep(known, text, line)) return -1;

            added++;
        }
        else
            return -1;

        text += next;
    }

    return added;
}

int known_same_name(const char *a, const char *b)
{
    for(;; a++, b++)
    {
        char x = *a == '/' ? '\\' : (char)tolower((unsigned char)*a);
        char y = *b == '/' ? '\\' : (char)tolower((unsigned char)*b);

        if(x != y) return 0;

        if(!x) return 1;
    }
}

/** How a file compares with one entry. */
static known_result compare(const known_entry *entry, const char hashes[HASH_COUNT][HASH_TEXT], uint64_t size)
{
    int same = 0, different = 0;

    for(int id = 0; id < HASH_COUNT; id++)
    {
        if(!entry->hash[id] || !hashes[id][0]) continue;

        if(!strcmp(entry->hash[id], hashes[id]))
            same++;
        else
            different++;
    }

    if(!same) return KNOWN_NONE;

    if(different || (entry->size != KNOWN_NO_SIZE && size != KNOWN_NO_SIZE && entry->size != size))
        return KNOWN_PARTIAL;

    return KNOWN_MATCH;
}

known_result known_find(const known_set *known, const char hashes[HASH_COUNT][HASH_TEXT], uint64_t size,
                        const char *name, known_entry **entry)
{
    known_result best = KNOWN_NONE;

    *entry = NULL;

    for(size_t i = 0; i < known->count; i++)
    {
        known_entry *e = &known->entries[i];
        known_result r = compare(e, hashes, size);

        // A match of the same name is the best there is; another match is better than a partial one.
        if(r == KNOWN_MATCH && name && known_same_name(e->name, name))
        {
            *entry = e;
            return KNOWN_MATCH;
        }

        if(r > best || (r == best && r == KNOWN_MATCH && *entry && (*entry)->used && !e->used))
        {
            best   = r;
            *entry = e;
        }
    }

    return best;
}