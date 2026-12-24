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

#include <dos64.h>
#include <ioctl.h>

#include "http.h"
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
                           size_t location_length, bool debug)
{
    if(s->repository_count == MAX_REPOSITORIES || name_length >= PKG_NAME_MAX || location_length >= PKG_PATH_MAX)
        return;

    repository *r = &s->repositories[s->repository_count++];

    memset(r, 0, sizeof(*r));
    memcpy(r->name, name, name_length);
    memcpy(r->location, location, location_length);
    r->debug = debug;

    // Without the separator at its end.
    for(size_t n = strlen(r->location); n > 3 && (r->location[n - 1] == '\\' || r->location[n - 1] == '/'); n--)
        r->location[n - 1] = '\0';
}

static void read_settings(pkg_state *s)
{
    char path[PKG_PATH_MAX];

    pkg_full_path(s, PKG_SETTINGS, path, sizeof(path));

    char *text = read_all(path, NULL);
    bool  in = false, debug = false;

    if(!text) return;

    for(char *line = strtok(text, "\r\n"); line; line = strtok(NULL, "\r\n"))
    {
        while(*line == ' ' || *line == '\t') line++;

        if(*line == '[')
        {
            debug = !dos64_strnicmp(line, "[Debug repositories]", 20);
            in    = debug || !dos64_strnicmp(line, "[Repositories]", 14);
        }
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

            if(n && l) add_repository(s, line, n, location, l, debug);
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

    fprintf(out, "; PKG's repositories, as \"name=location\": a directory, as E:\\PACKAGES, or an http:// or\n"
                 "; https:// address; those of debug packages in [Debug repositories].\n[Repositories]\n");

    for(int i = 0; i < s->repository_count; i++)
        if(!s->repositories[i].debug) fprintf(out, "%s=%s\n", s->repositories[i].name, s->repositories[i].location);

    bool any = false;

    for(int i = 0; i < s->repository_count; i++)
        if(s->repositories[i].debug)
        {
            if(!any) fprintf(out, "[Debug repositories]\n");

            any = true;
            fprintf(out, "%s=%s\n", s->repositories[i].name, s->repositories[i].location);
        }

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
        add_repository(s, name, 1, path, strlen(path), false);
    }

    // And DOS64's own, when the network is set up.
    if(http_network_up())
        add_repository(s, PKG_DEFAULT_NAME, strlen(PKG_DEFAULT_NAME), PKG_DEFAULT_URL, strlen(PKG_DEFAULT_URL), false);
}

// ----- Network repositories

/** The cache directory of a network repository, made when missing. */
static void cache_directory(const pkg_state *s, const repository *r, char *out, size_t size)
{
    char top[PKG_PATH_MAX];

    pkg_full_path(s, PKG_CACHE, top, sizeof(top));
    dos64_mkdir(top);
    snprintf(out, size, "%s\\%s", top, r->name);
    dos64_mkdir(out);
}

typedef struct
{
    FILE       *file;
    const char *name;
    uint64_t    done, total;
    unsigned    shown;
    bool        failed;
} download;

static bool to_file(void *context, const void *data, size_t size)
{
    download *d = context;

    if(fwrite(data, 1, size, d->file) != size)
    {
        d->failed = true;
        return false;
    }

    d->done += size;

    unsigned percent = d->total ? (unsigned)(d->done * 100 / d->total) : 0;

    if(d->name && d->total && percent != d->shown)
    {
        char what[PKG_PATH_MAX + 16];

        snprintf(what, sizeof(what), "Downloading %s", d->name);
        pkg_show_progress(what, d->done, d->total);
    }

    d->shown = percent;
    return true;
}

/**
 * Gets @p file of the repository at @p base into @p to, resuming what @p to holds when @p resume, showing its progress
 * under @p name when not NULL. False with why in @p why.
 */
static bool get_file(const char *base, const char *file, const char *to, bool resume, const char *name, char *why,
                     size_t why_size)
{
    char        address[PKG_PATH_MAX * 2];
    FILE       *out  = NULL;
    uint64_t    have = 0;
    http_result result;

    snprintf(address, sizeof(address), "%s/%s", base, file);

    for(char *p = address; *p; p++)
        if(*p == '\\') *p = '/';

    if(resume && (out = fopen(to, "rb")))
    {
        fseek(out, 0, SEEK_END);
        have = (uint64_t)ftell(out);
        fclose(out);
    }

    out = fopen(to, have ? "ab" : "wb");

    if(!out)
    {
        snprintf(why, why_size, "%s cannot be written", to);
        return false;
    }

    download    d      = {out, name, have, 0, 101, false};
    http_status status = http_get(address, have, to_file, &d, &result);

    // A server that sent all of it again, rather than the rest: it is written anew.
    if(status == HTTP_OK && have && !result.resumed)
    {
        fclose(out);
        out    = fopen(to, "wb");
        d      = (download){out, name, 0, 0, 101, false};
        status = out ? http_get(address, 0, to_file, &d, &result) : HTTP_NO_MEMORY;
    }

    if(out && fclose(out) != 0) d.failed = true;

    if(name && d.total) pkg_out("\n");

    if(d.failed)
    {
        snprintf(why, why_size, "%s cannot be written: is the disk full?", to);
        return false;
    }

    if(status != HTTP_OK)
    {
        snprintf(why, why_size, "%s: %s", address, result.message);
        return false;
    }

    return true;
}

/** Fetches a network repository's index and signature into its cache. False when the index could not be had. */
static bool refresh_index(const pkg_state *s, const repository *r, bool quiet)
{
    char directory[PKG_PATH_MAX], path[PKG_PATH_MAX + 32], why[512];

    char fresh[PKG_PATH_MAX + 32];

    cache_directory(s, r, directory, sizeof(directory));
    snprintf(path, sizeof(path), "%s\\%s", directory, PKG_INDEX_FILE);
    snprintf(fresh, sizeof(fresh), "%s\\INDEX.NEW", directory);

    // Fetched beside the cached index, which it replaces only once whole: a failed fetch leaves the old one. A
    // repository without INDEX.INI may be FreeDOS's, with index.gz, kept as INDEX.GZ.
    char freedos[PKG_PATH_MAX + 32], other[512];

    snprintf(freedos, sizeof(freedos), "%s\\INDEX.GZ", directory);

    bool is_freedos = false;

    if(!get_file(r->location, PKG_INDEX_FILE, fresh, false, NULL, why, sizeof(why)))
    {
        if(!(is_freedos = get_file(r->location, PKG_FREEDOS_INDEX_FILE, fresh, false, NULL, other, sizeof(other))))
        {
            dos64_delete(fresh);

            if(!quiet) pkg_out("Repository %s: %s\n", r->name, why);

            return false;
        }
    }

    dos64_delete(path);
    dos64_delete(freedos);

    if(is_freedos)
    {
        snprintf(path, sizeof(path), "%s\\%s", directory, PKG_SIGNATURE_FILE);
        dos64_delete(path);

        if(dos64_rename(fresh, freedos) < 0)
        {
            if(!quiet) pkg_out("Repository %s: %s cannot be written\n", r->name, freedos);

            return false;
        }

        return true;
    }

    if(dos64_rename(fresh, path) < 0)
    {
        if(!quiet) pkg_out("Repository %s: %s cannot be written\n", r->name, path);

        return false;
    }

    // Without a signature on the server, none in the cache either: the index is then unsigned.
    snprintf(path, sizeof(path), "%s\\%s", directory, PKG_SIGNATURE_FILE);

    snprintf(fresh, sizeof(fresh), "%s\\SIG.NEW", directory);
    dos64_delete(path);

    if(get_file(r->location, PKG_SIGNATURE_FILE, fresh, false, NULL, why, sizeof(why)))
        dos64_rename(fresh, path);
    else
        dos64_delete(fresh);

    return true;
}

char *pkg_fetch_signature(const pkg_state *s, const repository *r, const char *file)
{
    char path[PKG_PATH_MAX * 2 + 8], signed_file[PKG_PATH_MAX + 8];

    snprintf(signed_file, sizeof(signed_file), "%s%s", file, PKG_SIGNATURE_EXTENSION);

    if(!http_is_url(r->location))
    {
        // A package named by its file: its signature is beside it.
        if(r->files)
            snprintf(path, sizeof(path), "%s", signed_file);
        else
            snprintf(path, sizeof(path), "%s\\%s", r->location, signed_file);

        for(char *p = path; *p; p++)
            if(*p == '/') *p = '\\';

        return read_all(path, NULL);
    }

    char        directory[PKG_PATH_MAX], why[512];
    const char *base = strrchr(signed_file, '/') ? strrchr(signed_file, '/') + 1 : signed_file;

    cache_directory(s, r, directory, sizeof(directory));
    snprintf(path, sizeof(path), "%s\\%s", directory, base);

    char *text = get_file(r->location, signed_file, path, false, NULL, why, sizeof(why)) ? read_all(path, NULL) : NULL;

    dos64_delete(path);
    return text;
}

char *pkg_read_location(const pkg_state *s, const char *location)
{
    if(!http_is_url(location)) return read_all(location, NULL);

    char        top[PKG_PATH_MAX], path[PKG_PATH_MAX + 32], base[PKG_PATH_MAX], why[512];
    const char *slash = strrchr(location, '/');

    // Fetched as a repository's file is: the address up to its last part, then that part.
    if(!slash || (size_t)(slash - location) >= sizeof(base)) return NULL;

    snprintf(base, sizeof(base), "%.*s", (int)(slash - location), location);
    pkg_full_path(s, PKG_CACHE, top, sizeof(top));
    dos64_mkdir(top);
    snprintf(path, sizeof(path), "%s\\FETCHED.TMP", top);

    char *text = get_file(base, slash + 1, path, false, NULL, why, sizeof(why)) ? read_all(path, NULL) : NULL;

    if(!text) pkg_out("%s\n", why);

    dos64_delete(path);
    return text;
}

bool pkg_fetch(const pkg_state *s, const repository *r, const char *file, char *out, size_t size)
{
    if(!http_is_url(r->location))
    {
        if(r->files)
            snprintf(out, size, "%s", file);
        else
            snprintf(out, size, "%s\\%s", r->location, file);

        for(char *p = out; *p; p++)
            if(*p == '/') *p = '\\';

        return true;
    }

    char        directory[PKG_PATH_MAX], why[512];
    const char *base = strrchr(file, '/') ? strrchr(file, '/') + 1 : file;

    cache_directory(s, r, directory, sizeof(directory));
    snprintf(out, size, "%s\\%s", directory, base);

    if(get_file(r->location, file, out, true, base, why, sizeof(why))) return true;

    pkg_out("%s\n", why);
    return false;
}

/** Whether a key of PKGKEYS verifies @p signature of the data whose SHA-256 is @p digest. */
bool pkg_trusted(const pkg_state *s, const uint8_t digest[32], const char *signature)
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

        ok = key && pkg_verify_digest(digest, signature, (const uint8_t *)key, key_size);
        free(key);
    }

    if(search >= 0) dos64_find_close(search);

    free(data);
    return ok;
}

/** Reads a FreeDOS repository's index, @p path, gzip's: unsigned, it is used only with /UNSIGNED. */
static void load_freedos_index(pkg_state *s, repository *r, const char *path, bool quiet)
{
    char   error[200];
    size_t size;

    r->freedos = true;

    if(!s->allow_unsigned)
    {
        if(!quiet)
            pkg_out("Repository %s: FreeDOS's repositories are not signed, and are used only with /UNSIGNED\n",
                    r->name);

        return;
    }

    char *gz   = read_all(path, &size);
    char *text = gz ? pkg_gunzip(gz, size, 16u << 20, NULL) : NULL;

    free(gz);

    if(!text)
    {
        if(!quiet) pkg_out("Repository %s: %s cannot be read\n", r->name, path);

        return;
    }

    if(!pkg_freedos_index_parse(text, &r->index, error, sizeof(error)))
    {
        if(!quiet) pkg_out("Repository %s: its index is damaged (%s)\n", r->name, error);
    }
    else
        r->loaded = true;

    free(text);
}

static void load_index(pkg_state *s, repository *r, bool quiet)
{
    char   path[PKG_PATH_MAX + 32], error[200], from[PKG_PATH_MAX];
    size_t size;

    snprintf(from, sizeof(from), "%s", r->location);

    // A network repository's index is read from the cache, fetched again by UPDATE or when the cache has none.
    if(http_is_url(r->location))
    {
        cache_directory(s, r, from, sizeof(from));
        char gz[PKG_PATH_MAX + 32];

        snprintf(path, sizeof(path), "%s\\%s", from, PKG_INDEX_FILE);
        snprintf(gz, sizeof(gz), "%s\\INDEX.GZ", from);

        bool cached = dos64_get_attributes(path) >= 0 || dos64_get_attributes(gz) >= 0;

        if((s->refresh || !cached) && !refresh_index(s, r, quiet) && !cached) return;
    }

    snprintf(path, sizeof(path), "%s\\%s", from, PKG_INDEX_FILE);

    // Without INDEX.INI, FreeDOS's index.gz: a FreeDOS repository, which is never signed.
    if(dos64_get_attributes(path) < 0)
    {
        snprintf(path, sizeof(path), "%s\\%s", from, PKG_FREEDOS_INDEX_FILE);

        if(dos64_get_attributes(path) >= 0)
        {
            load_freedos_index(s, r, path, quiet);
            return;
        }

        snprintf(path, sizeof(path), "%s\\%s", from, PKG_INDEX_FILE);
    }

    char *index = read_all(path, &size);

    if(!index)
    {
        if(!quiet) pkg_out("Repository %s: %s cannot be read\n", r->name, path);

        return;
    }

    snprintf(path, sizeof(path), "%s\\%s", from, PKG_SIGNATURE_FILE);

    char *signature = read_all(path, NULL);

    uint8_t digest[32];

    pkg_sha256(index, size, digest);

    // A signature there must verify; none at all is allowed only when told.
    if(signature ? !pkg_trusted(s, digest, signature) : !s->allow_unsigned)
    {
        if(!quiet)
            pkg_out(signature ? "Repository %s: its signature does not verify with a key of \\%s: it is not used\n"
                              : "Repository %s: its index is not signed, and is used only with /UNSIGNED\n",
                    r->name, PKG_KEYS);

        free(index);
        free(signature);
        return;
    }

    if(!pkg_index_parse(index, &r->index, error, sizeof(error)))
    {
        if(!quiet) pkg_out("Repository %s: its index is damaged (%s)\n", r->name, error);
    }
    else
    {
        r->loaded   = true;
        r->verified = signature != NULL;
    }

    free(index);
    free(signature);
}

/** Whether a repository before the @p before-th, of the same kind, offers @p e's version of its package. */
static bool offered_before(const pkg_state *s, int before, const pkg_index_entry *e)
{
    for(int k = 0; k < before; k++)
    {
        const repository *r = &s->repositories[k];

        if(r->debug != s->repositories[before].debug) continue;

        for(uint32_t j = 0; r->loaded && j < r->index.count; j++)
            if(!pkg_name_compare(r->index.entries[j].name, e->name) &&
               !pkg_version_compare(r->index.entries[j].version, e->version))
                return true;
    }

    return false;
}

void pkg_load_repositories(pkg_state *s, bool quiet, bool indexes)
{
    read_settings(s);

    if(!s->repository_count) find_repositories(s);

    for(int i = 0; indexes && i < s->repository_count; i++)
    {
        repository *r = &s->repositories[i];

        load_index(s, r, quiet);

        for(uint32_t j = 0; r->loaded && j < r->index.count; j++)
        {
            // The newest version is offered, whichever repository has it; the same version, which several have,
            // only from the first of them.
            if(offered_before(s, i, &r->index.entries[j])) continue;

            // A debug repository's packages are kept apart, never offered with the others.
            offer   **list   = r->debug ? &s->debug_offers : &s->offers;
            uint32_t *count  = r->debug ? &s->debug_offer_count : &s->offer_count;
            offer    *bigger = realloc(*list, (*count + 1) * sizeof(offer));

            if(!bigger) break;

            *list              = bigger;
            bigger[(*count)++] = (offer){&r->index.entries[j], r};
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

void pkg_reload(pkg_state *s, bool refresh)
{
    for(int i = 0; i < s->repository_count; i++) pkg_index_free(&s->repositories[i].index);

    free(s->offers);
    free(s->debug_offers);
    s->offers            = NULL;
    s->offer_count       = 0;
    s->debug_offers      = NULL;
    s->debug_offer_count = 0;
    s->repository_count  = 0;
    s->refresh           = refresh;
    pkg_load_repositories(s, false, true);
    s->refresh = false;

    pkg_db_free(&s->db);

    if(pkg_db_load(&s->target, &s->db) != PKG_OK)
        pkg_out("The records of the installed packages, in %c:\\%s, cannot be read\n", s->drive, PKG_RECORDS);
}