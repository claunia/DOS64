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
 * @file repository.c
 * @brief PKG's repositories: PKG.INI, their indexes, and whether their signatures are trusted.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>

#include "pkg.h"

void pkg_full_path(const pkg_state *s, const char *path, char *out, size_t size)
{ snprintf(out, size, "%c:\\%s", s->drive, path); }

/** A whole file, from malloc, with a zero after it; NULL when it cannot be read. */
static char *read_all(const char *path, size_t *size)
{
    FILE *in = fopen(path, "rb");

    if(!in) return NULL;

    size_t capacity = 65536, used = 0, got;
    char  *data = malloc(capacity);

    while(data && (got = fread(data + used, 1, capacity - used - 1, in)) > 0)
        if((used += got) + 1 == capacity)
        {
            char *bigger = realloc(data, capacity *= 2);

            if(!bigger) free(data);

            data = bigger;
        }

    fclose(in);

    if(data) data[used] = '\0';

    if(size) *size = used;

    return data;
}

static void add_repository(pkg_state *s, const char *name, size_t name_length, const char *location,
                           size_t location_length)
{
    if(s->repository_count == MAX_REPOSITORIES || name_length >= PKG_NAME_MAX || location_length >= PKG_PATH_MAX)
        return;

    repository *r = &s->repositories[s->repository_count++];

    memset(r, 0, sizeof(*r));
    memcpy(r->name, name, name_length);
    memcpy(r->location, location, location_length);

    // Without the separator at its end.
    for(size_t n = strlen(r->location); n > 3 && r->location[n - 1] == '\\'; n--) r->location[n - 1] = '\0';
}

static void read_settings(pkg_state *s)
{
    char path[PKG_PATH_MAX];

    pkg_full_path(s, PKG_SETTINGS, path, sizeof(path));

    char *text = read_all(path, NULL);
    bool  in   = false;

    if(!text) return;

    for(char *line = strtok(text, "\r\n"); line; line = strtok(NULL, "\r\n"))
    {
        while(*line == ' ' || *line == '\t') line++;

        if(*line == '[')
            in = !dos64_strnicmp(line, "[Repositories]", 14);
        else if(in && *line != ';')
        {
            char *equals = strchr(line, '=');

            if(!equals) continue;

            size_t n = (size_t)(equals - line);

            while(n && (line[n - 1] == ' ' || line[n - 1] == '\t')) n--;

            char *location = equals + 1;

            while(*location == ' ' || *location == '\t') location++;

            size_t l = strlen(location);

            while(l && (location[l - 1] == ' ' || location[l - 1] == '\t')) l--;

            if(n && l) add_repository(s, line, n, location, l);
        }
    }

    free(text);
}

bool pkg_save_repositories(const pkg_state *s)
{
    char path[PKG_PATH_MAX];

    pkg_full_path(s, PKG_SETTINGS, path, sizeof(path));

    FILE *out = fopen(path, "w");

    if(!out) return false;

    fprintf(out, "; PKG's repositories, as \"name=location\": a directory, as E:\\PACKAGES.\n[Repositories]\n");

    for(int i = 0; i < s->repository_count; i++)
        fprintf(out, "%s=%s\n", s->repositories[i].name, s->repositories[i].location);

    return fclose(out) == 0;
}

/** Without repositories set, those on the drives: \PACKAGES with its index, as DOS64's CD has it. */
static void find_repositories(pkg_state *s)
{
    for(int drive = 3; drive <= 26; drive++)
    {
        dos64_disk_info info;
        char            path[32], name[2] = {(char)('A' + drive - 1), 0};

        // A drive without its medium is passed over, rather than asked for.
        if(dos64_ioctl(drive, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0 || !info.media_present) continue;

        snprintf(path, sizeof(path), "%c:\\PACKAGES\\%s", name[0], PKG_INDEX_FILE);

        if(dos64_get_attributes(path) < 0) continue;

        snprintf(path, sizeof(path), "%c:\\PACKAGES", name[0]);
        add_repository(s, name, 1, path, strlen(path));
    }
}

/** Whether a key of PKGKEYS verifies the index's signature. */
static bool trusted(const pkg_state *s, const char *index, size_t size, const char *signature)
{
    char             pattern[PKG_PATH_MAX], path[PKG_PATH_MAX + 32];
    dos64_find_data *data = malloc(sizeof(*data));
    bool             ok   = false;

    if(!data) return false;

    pkg_full_path(s, PKG_KEYS "\\*.PEM", pattern, sizeof(pattern));

    int64_t search = dos64_find_first(pattern, 0, data);

    for(bool more = search >= 0; more && !ok; more = dos64_find_next(search, data) >= 0)
    {
        size_t key_size;

        snprintf(path, sizeof(path), "%c:\\%s\\%s", s->drive, PKG_KEYS, data->name);

        char *key = read_all(path, &key_size);

        ok = key && pkg_verify((const uint8_t *)index, size, signature, (const uint8_t *)key, key_size);
        free(key);
    }

    if(search >= 0) dos64_find_close(search);

    free(data);
    return ok;
}

static void load_index(pkg_state *s, repository *r, bool quiet)
{
    char   path[PKG_PATH_MAX + 32], error[200];
    size_t size;

    snprintf(path, sizeof(path), "%s\\%s", r->location, PKG_INDEX_FILE);

    char *index = read_all(path, &size);

    if(!index)
    {
        if(!quiet) printf("Repository %s: %s cannot be read\n", r->name, path);

        return;
    }

    snprintf(path, sizeof(path), "%s\\%s", r->location, PKG_SIGNATURE_FILE);

    char *signature = read_all(path, NULL);

    // A signature there must verify; none at all is allowed only when told.
    if(signature ? !trusted(s, index, size, signature) : !s->allow_unsigned)
    {
        if(!quiet)
            printf(signature ? "Repository %s: its signature does not verify with a key of \\%s: it is not used\n"
                             : "Repository %s: its index is not signed, and is used only with /UNSIGNED\n",
                   r->name, PKG_KEYS);

        free(index);
        free(signature);
        return;
    }

    if(!pkg_index_parse(index, &r->index, error, sizeof(error)))
    {
        if(!quiet) printf("Repository %s: its index is damaged (%s)\n", r->name, error);
    }
    else
    {
        r->loaded   = true;
        r->verified = signature != NULL;
    }

    free(index);
    free(signature);
}

void pkg_load_repositories(pkg_state *s, bool quiet)
{
    read_settings(s);

    if(!s->repository_count) find_repositories(s);

    for(int i = 0; i < s->repository_count; i++)
    {
        repository *r = &s->repositories[i];

        load_index(s, r, quiet);

        for(uint32_t j = 0; r->loaded && j < r->index.count; j++)
        {
            offer *bigger = realloc(s->offers, (s->offer_count + 1) * sizeof(offer));

            if(!bigger) break;

            s->offers                   = bigger;
            s->offers[s->offer_count++] = (offer){&r->index.entries[j], r};
        }
    }
}

const offer *pkg_find_offer(const pkg_state *s, const char *name)
{
    const offer *best = NULL;

    for(uint32_t i = 0; i < s->offer_count; i++)
    {
        const offer *o = &s->offers[i];

        if(!pkg_name_compare(o->entry->name, name) &&
           (!best || pkg_version_compare(o->entry->version, best->entry->version) > 0))
            best = o;
    }

    return best;
}