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
 * @file index.c
 * @brief Repositories' indexes, INDEX.INI and FreeDOS's index.gz, and FreeDOS's LSM files.
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pkg/index.h>

void pkg_index_init(pkg_index *index) { memset(index, 0, sizeof(*index)); }

void pkg_index_entry_free(pkg_index_entry *entry)
{
    free(entry->depends);
    free(entry->conflicts);
    entry->depends = entry->conflicts = NULL;
    entry->depend_count = entry->conflict_count = 0;
}

void pkg_index_free(pkg_index *index)
{
    for(uint32_t i = 0; i < index->count; i++) pkg_index_entry_free(&index->entries[i]);

    free(index->entries);
    pkg_index_init(index);
}

static pkg_dependency *copy_list(const pkg_dependency *list, uint32_t count, bool *ok)
{
    if(!count) return NULL;

    pkg_dependency *copy = malloc(count * sizeof(pkg_dependency));

    if(!copy)
        *ok = false;
    else
        memcpy(copy, list, count * sizeof(pkg_dependency));

    return copy;
}

bool pkg_index_add(pkg_index *index, const pkg_index_entry *entry)
{
    if(index->count == index->capacity)
    {
        uint32_t         capacity = index->capacity ? index->capacity * 2 : 16;
        pkg_index_entry *bigger   = realloc(index->entries, capacity * sizeof(pkg_index_entry));

        if(!bigger) return false;

        index->entries  = bigger;
        index->capacity = capacity;
    }

    bool             ok = true;
    pkg_index_entry *e  = &index->entries[index->count];

    *e           = *entry;
    e->depends   = copy_list(entry->depends, entry->depend_count, &ok);
    e->conflicts = copy_list(entry->conflicts, entry->conflict_count, &ok);

    if(!ok)
    {
        pkg_index_entry_free(e);
        return false;
    }

    index->count++;
    return true;
}

void pkg_index_entry_of(const pkg_manifest *m, pkg_index_entry *e)
{
    bool ok = true;

    memset(e, 0, sizeof(*e));
    snprintf(e->name, sizeof(e->name), "%s", m->name);
    snprintf(e->version, sizeof(e->version), "%s", m->version);
    snprintf(e->title, sizeof(e->title), "%s", m->title);
    snprintf(e->description, sizeof(e->description), "%s", m->description);
    snprintf(e->group, sizeof(e->group), "%s", m->group);
    snprintf(e->licenses, sizeof(e->licenses), "%s", m->licenses);
    e->kind           = PKG_KIND_DOS64;
    e->depends        = copy_list(m->depends, m->depend_count, &ok);
    e->depend_count   = e->depends ? m->depend_count : 0;
    e->conflicts      = copy_list(m->conflicts, m->conflict_count, &ok);
    e->conflict_count = e->conflicts ? m->conflict_count : 0;
}

const pkg_index_entry *pkg_index_find(const pkg_index *index, const char *name)
{
    const pkg_index_entry *best = NULL;

    for(uint32_t i = 0; i < index->count; i++)
    {
        const pkg_index_entry *e = &index->entries[i];

        if(!pkg_name_compare(e->name, name) && (!best || pkg_version_compare(e->version, best->version) > 0)) best = e;
    }

    return best;
}

// ----- Reading

static bool is_space(char c) { return c == ' ' || c == '\t'; }

static bool copy_value(char *out, size_t size, const char *text, size_t length)
{
    while(length && is_space(*text)) text++, length--;

    while(length && is_space(text[length - 1])) length--;

    if(length >= size) return false;

    memcpy(out, text, length);
    out[length] = '\0';
    return true;
}

static bool fail(char *error, size_t size, unsigned line, const char *what)
{
    if(error) snprintf(error, size, "line %u: %s", line, what);

    return false;
}

/** Whether a package's file is a name in the repository: not absolute, without a drive or "..". */
static bool safe_file(const char *file)
{
    if(!file[0] || file[0] == '\\' || file[0] == '/' || strchr(file, ':')) return false;

    for(const char *p = file; *p;)
    {
        size_t n = strcspn(p, "\\/");

        if(n == 2 && p[0] == '.' && p[1] == '.') return false;

        p += n + (p[n] ? 1 : 0);
    }

    return true;
}

/** Checks the entry that ends at @p line and adds it. */
static bool finish(pkg_index *index, pkg_index_entry *e, bool *open, unsigned line, char *error, size_t size)
{
    if(!*open) return true;

    *open = false;

    const char *what = !pkg_name_valid(e->name) ? "a package's Name is missing or not letters, digits, - and _"
                       : !e->version[0]         ? "a package has no Version"
                       : !safe_file(e->file)    ? "a package's File is missing or not in the repository"
                                                : NULL;

    if(what)
    {
        pkg_index_entry_free(e);
        return fail(error, size, line, what);
    }

    // The index takes the dependencies as they are.
    if(index->count == index->capacity)
    {
        uint32_t         capacity = index->capacity ? index->capacity * 2 : 16;
        pkg_index_entry *bigger   = realloc(index->entries, capacity * sizeof(pkg_index_entry));

        if(!bigger)
        {
            pkg_index_entry_free(e);
            return fail(error, size, line, "there is not enough memory");
        }

        index->entries  = bigger;
        index->capacity = capacity;
    }

    index->entries[index->count++] = *e;
    memset(e, 0, sizeof(*e));
    return true;
}

static bool entry_key(pkg_index_entry *e, const char *key, size_t key_length, const char *value, size_t length,
                      const char **what)
{
#define IS(k) (key_length == sizeof(k) - 1 && !strncmp(key, k, key_length))

    char text[PKG_TEXT_MAX * 2];

    *what = "a value is too long";

    if(IS("Name")) return copy_value(e->name, sizeof(e->name), value, length);
    if(IS("Version")) return copy_value(e->version, sizeof(e->version), value, length);
    if(IS("File")) return copy_value(e->file, sizeof(e->file), value, length);
    if(IS("Title")) return copy_value(e->title, sizeof(e->title), value, length);
    if(IS("Description")) return copy_value(e->description, sizeof(e->description), value, length);
    if(IS("Group")) return copy_value(e->group, sizeof(e->group), value, length);
    if(IS("Licenses")) return copy_value(e->licenses, sizeof(e->licenses), value, length);

    if(!copy_value(text, sizeof(text), value, length)) return false;

    if(IS("Kind"))
    {
        *what   = "a package's Kind is not DOS64 or FreeDOS";
        e->kind = !strcmp(text, "FreeDOS") ? PKG_KIND_FREEDOS : PKG_KIND_DOS64;
        return !strcmp(text, "FreeDOS") || !strcmp(text, "DOS64");
    }

    if(IS("Size"))
    {
        char *end;

        *what   = "a package's Size is not a number";
        e->size = strtoull(text, &end, 10);
        return text[0] && !*end;
    }

    if(IS("SHA256"))
    {
        *what = "a package's SHA256 is not 64 hexadecimal digits";
        return strlen(text) == 64 && pkg_unhex(text, e->sha256);
    }

    *what = "a dependency is not NAME, or NAME followed by =, <, <=, > or >= and a version";

    if(IS("Depends"))
    {
        free(e->depends);
        return pkg_dependencies_parse(text, &e->depends, &e->depend_count);
    }

    if(IS("Conflicts"))
    {
        free(e->conflicts);
        return pkg_dependencies_parse(text, &e->conflicts, &e->conflict_count);
    }

#undef IS

    // Keys a later version may add are passed over.
    return true;
}

bool pkg_index_parse(const char *text, pkg_index *index, char *error, size_t error_size)
{
    enum
    {
        NONE,
        REPOSITORY,
        PACKAGE,
        OTHER
    } in = NONE;

    pkg_index_entry e;
    bool            open = false;
    unsigned        line = 0;

    pkg_index_init(index);
    memset(&e, 0, sizeof(e));

    if(!strncmp(text, "\xEF\xBB\xBF", 3)) text += 3;

    for(const char *at = text; *at;)
    {
        const char *end    = strpbrk(at, "\r\n");
        size_t      length = end ? (size_t)(end - at) : strlen(at);
        const char *p      = at;

        line++;
        at += length;

        if(*at == '\r') at++;

        if(*at == '\n') at++;

        while(length && is_space(*p)) p++, length--;

        if(!length || *p == ';') continue;

        if(*p == '[')
        {
            if(!finish(index, &e, &open, line, error, error_size))
            {
                pkg_index_free(index);
                return false;
            }

            in   = length >= 9 && !strncmp(p, "[Package]", 9)        ? PACKAGE
                   : length >= 12 && !strncmp(p, "[Repository]", 12) ? REPOSITORY
                                                                     : OTHER;
            open = in == PACKAGE;
            continue;
        }

        const char *equals = memchr(p, '=', length);

        if(in == NONE || !equals)
        {
            pkg_index_entry_free(&e);
            pkg_index_free(index);
            return fail(error, error_size, line, "a line is not a key and its value");
        }

        size_t key_length = (size_t)(equals - p);

        while(key_length && is_space(p[key_length - 1])) key_length--;

        const char *value   = equals + 1;
        size_t      vlength = length - (size_t)(value - p);
        const char *what    = NULL;
        bool        ok      = true;

        if(in == REPOSITORY && key_length == 5 && !strncmp(p, "Title", 5))
        {
            ok   = copy_value(index->title, sizeof(index->title), value, vlength);
            what = "the repository's Title is too long";
        }
        else if(in == PACKAGE)
            ok = entry_key(&e, p, key_length, value, vlength, &what);

        if(!ok)
        {
            pkg_index_entry_free(&e);
            pkg_index_free(index);
            return fail(error, error_size, line, what);
        }
    }

    if(!finish(index, &e, &open, line, error, error_size))
    {
        pkg_index_free(index);
        return false;
    }

    return true;
}

// ----- Writing

typedef struct
{
    char  *text;
    size_t used, size;
    bool   failed;
} builder;

static void add(builder *b, const char *format, ...) __attribute__((format(printf, 2, 3)));

static void add(builder *b, const char *format, ...)
{
    while(!b->failed)
    {
        va_list arguments;

        va_start(arguments, format);

        int n = vsnprintf(b->text + b->used, b->size - b->used, format, arguments);

        va_end(arguments);

        if(n >= 0 && b->used + (size_t)n < b->size)
        {
            b->used += (size_t)n;
            return;
        }

        size_t size   = b->size * 2 + (n > 0 ? (size_t)n : 0);
        char  *bigger = realloc(b->text, size);

        if(!bigger)
            b->failed = true;
        else
        {
            b->text = bigger;
            b->size = size;
        }
    }
}

char *pkg_index_format(const pkg_index *index)
{
    builder b = {malloc(8192), 0, 8192, false};

    if(!b.text) return NULL;

    b.text[0] = '\0';

    if(index->title[0]) add(&b, "[Repository]\r\nTitle=%s\r\n", index->title);

    for(uint32_t i = 0; i < index->count; i++)
    {
        const pkg_index_entry *e = &index->entries[i];
        char                   hash[65], depends[PKG_TEXT_MAX * 2], conflicts[PKG_TEXT_MAX * 2];

        pkg_hex(e->sha256, hash);
        pkg_dependencies_format(e->depends, e->depend_count, depends, sizeof(depends));
        pkg_dependencies_format(e->conflicts, e->conflict_count, conflicts, sizeof(conflicts));

        add(&b, "%s[Package]\r\nName=%s\r\nKind=%s\r\nVersion=%s\r\nFile=%s\r\nSize=%llu\r\nSHA256=%s\r\n",
            b.used ? "\r\n" : "", e->name, e->kind == PKG_KIND_FREEDOS ? "FreeDOS" : "DOS64", e->version, e->file,
            (unsigned long long)e->size, hash);

        if(e->title[0]) add(&b, "Title=%s\r\n", e->title);
        if(e->description[0]) add(&b, "Description=%s\r\n", e->description);
        if(e->group[0]) add(&b, "Group=%s\r\n", e->group);
        if(e->licenses[0]) add(&b, "Licenses=%s\r\n", e->licenses);
        if(depends[0]) add(&b, "Depends=%s\r\n", depends);
        if(conflicts[0]) add(&b, "Conflicts=%s\r\n", conflicts);
    }

    if(b.failed)
    {
        free(b.text);
        return NULL;
    }

    return b.text;
}

// ----- LSM

static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

static bool same(const char *a, size_t length, const char *b)
{
    if(strlen(b) != length) return false;

    for(size_t i = 0; i < length; i++)
        if(lower(a[i]) != lower(b[i])) return false;

    return true;
}

/** Appends @p text, @p length bytes, to @p out, a blank between. */
static void append(char *out, size_t size, const char *text, size_t length)
{
    size_t at = strlen(out);

    while(length && is_space(*text)) text++, length--;

    while(length && is_space(text[length - 1])) length--;

    if(at && length && at + 1 < size) out[at++] = ' ';

    if(at + length >= size) length = at < size ? size - at - 1 : 0;

    memcpy(out + at, text, length);
    out[at + length] = '\0';
}

bool pkg_lsm_parse(const char *text, pkg_lsm *lsm)
{
    char *field = NULL;
    bool  begun = false;

    memset(lsm, 0, sizeof(*lsm));

    if(!strncmp(text, "\xEF\xBB\xBF", 3)) text += 3;

    for(const char *at = text; *at;)
    {
        const char *end    = strpbrk(at, "\r\n");
        size_t      length = end ? (size_t)(end - at) : strlen(at);
        const char *p      = at;

        at += length;

        if(*at == '\r') at++;

        if(*at == '\n') at++;

        if(!begun)
        {
            begun = length >= 6 && !strncmp(p, "Begin3", 6);
            continue;
        }

        if(length >= 3 && !strncmp(p, "End", 3) && (length == 3 || is_space(p[3]))) break;

        // A line starting with blanks goes on with the field before it.
        if(length && is_space(*p))
        {
            if(field) append(field, PKG_TEXT_MAX, p, length);

            continue;
        }

        const char *colon = memchr(p, ':', length);

        field = NULL;

        if(!colon) continue;

        size_t      key   = (size_t)(colon - p);
        const char *value = colon + 1;
        size_t      n     = length - key - 1;

        if(same(p, key, "Title"))
            append(lsm->title, sizeof(lsm->title), value, n);
        else if(same(p, key, "Version"))
            append(lsm->version, sizeof(lsm->version), value, n);
        else if(same(p, key, "Description"))
            append(field = lsm->description, sizeof(lsm->description), value, n);
        else if(same(p, key, "Copying-policy"))
            append(field = lsm->copying, sizeof(lsm->copying), value, n);
        else if(same(p, key, "Primary-site"))
            append(lsm->site, sizeof(lsm->site), value, n);
    }

    // A version is one word: FreeDOS's often add a date or notes after it.
    lsm->version[strcspn(lsm->version, " \t")] = '\0';

    return begun && lsm->version[0];
}

// ----- Entries from packages

static bool entry_fail(char *error, size_t size, const char *what)
{
    if(error && size) snprintf(error, size, "%s", what);

    return false;
}

static bool dos64_entry(const pkg_zip *zip, pkg_index_entry *e, char *error, size_t size)
{
    const pkg_zip_entry *manifest = pkg_zip_find(zip, PKG_MANIFEST_FILE);
    pkg_zip_status       status;
    char                *text = manifest ? pkg_zip_extract_text(zip, manifest, 16u << 20, &status) : NULL;
    pkg_manifest         m;

    if(!text) return entry_fail(error, size, "the package has no PACKAGE.INI");

    bool ok = pkg_manifest_parse(text, &m, error, size);

    free(text);

    if(ok) pkg_index_entry_of(&m, e);

    pkg_manifest_free(&m);
    return ok;
}

/** Whether @p name, as the archive has it, is APPINFO\SOMETHING.LSM. */
static bool lsm_name(const char *name)
{
    size_t length = strlen(name);

    if(length < 13 || strchr(name + 8, '\\')) return false;

    for(size_t i = 0; i < 8; i++)
        if(lower(name[i]) != "appinfo\\"[i]) return false;

    return same(name + length - 4, 4, ".lsm");
}

static bool freedos_entry(const pkg_zip *zip, const char *name, pkg_index_entry *e, char *error, size_t size)
{
    char                 path[PKG_PATH_MAX];
    const pkg_zip_entry *lsm = NULL;

    snprintf(path, sizeof(path), "APPINFO\\%s.LSM", name);
    lsm = pkg_zip_find(zip, path);

    for(uint32_t i = 0; i < zip->count && !lsm; i++)
        if(lsm_name(zip->entries[i].name)) lsm = &zip->entries[i];

    pkg_zip_status status;
    char          *text = lsm ? pkg_zip_extract_text(zip, lsm, 1u << 20, &status) : NULL;
    pkg_lsm        d;

    if(!text) return entry_fail(error, size, "a FreeDOS package has APPINFO\\NAME.LSM, and this one has none");

    bool ok = pkg_lsm_parse(text, &d);

    free(text);

    if(!ok) return entry_fail(error, size, "its LSM file has no Begin3 or no Version");

    e->kind = PKG_KIND_FREEDOS;
    snprintf(e->name, sizeof(e->name), "%s", name);
    snprintf(e->version, sizeof(e->version), "%s", d.version);
    snprintf(e->title, sizeof(e->title), "%s", d.title[0] ? d.title : name);
    snprintf(e->description, sizeof(e->description), "%s", d.description);
    snprintf(e->group, sizeof(e->group), "FreeDOS");
    snprintf(e->licenses, sizeof(e->licenses), "%s", d.copying);
    return true;
}

bool pkg_index_entry_of_zip(const pkg_zip *zip, pkg_kind kind, const char *name, pkg_index_entry *entry, char *error,
                            size_t error_size)
{
    memset(entry, 0, sizeof(*entry));

    return kind == PKG_KIND_DOS64 ? dos64_entry(zip, entry, error, error_size)
                                  : freedos_entry(zip, name, entry, error, error_size);
}

// ----- FreeDOS's repositories

/** The next tab-separated field of @p line, ending at @p end, into @p out; false when there is none. */
static bool field(const char **line, const char *end, char *out, size_t size)
{
    if(*line > end) return false;

    const char *tab    = memchr(*line, '\t', (size_t)(end - *line));
    size_t      length = (size_t)((tab ? tab : end) - *line);

    // Longer than the field holds: cut, as a description may be.
    snprintf(out, size, "%.*s", (int)length, *line);
    *line = tab ? tab + 1 : end + 1;
    return true;
}

bool pkg_freedos_index_parse(const char *text, pkg_index *index, char *error, size_t error_size)
{
    char     group[64] = "", value[PKG_TEXT_MAX];
    unsigned line      = 0;

    if(!strncmp(text, "\xEF\xBB\xBF", 3)) text += 3;

    for(const char *at = text; *at;)
    {
        const char *end  = strpbrk(at, "\r\n");
        const char *stop = end ? end : at + strlen(at);
        const char *p    = at;

        line++;
        at = stop;

        if(*at == '\r') at++;

        if(*at == '\n') at++;

        if(p == stop) continue;

        // The first line: FD-REPOv1, the build time, the group, the number of packages.
        if(line == 1)
        {
            if(!field(&p, stop, value, sizeof(value)) || strcmp(value, "FD-REPOv1"))
                return fail(error, error_size, line, "this is not a FreeDOS repository's index (FD-REPOv1)");

            field(&p, stop, value, sizeof(value));
            field(&p, stop, group, sizeof(group));
            continue;
        }

        pkg_index_entry e;
        char            crc[16];

        memset(&e, 0, sizeof(e));

        if(!field(&p, stop, value, sizeof(value)) || !field(&p, stop, e.version, sizeof(e.version)) ||
           !field(&p, stop, e.description, sizeof(e.description)) || !field(&p, stop, crc, sizeof(crc)))
            return fail(error, error_size, line, "a package's line is its name, version, description and CRC-32");

        char *crc_end = NULL;

        e.crc32 = (uint32_t)strtoul(crc, &crc_end, 16);

        if(!crc[0] || *crc_end) return fail(error, error_size, line, "a package's CRC-32 is 8 hexadecimal digits");

        // DOS64 names packages in capitals; the server names the file as the index does.
        if(strlen(value) >= sizeof(e.name)) continue;

        for(size_t i = 0; value[i]; i++)
            e.name[i] = value[i] >= 'a' && value[i] <= 'z' ? (char)(value[i] - 32) : value[i];

        // A name DOS64 cannot hold is passed over, not the whole index.
        if(!pkg_name_valid(e.name)) continue;

        e.kind     = PKG_KIND_FREEDOS;
        e.crc_only = true;
        snprintf(e.file, sizeof(e.file), "%s.zip", value);
        snprintf(e.title, sizeof(e.title), "%s", value);
        snprintf(e.group, sizeof(e.group), "%s", group[0] ? group : "FreeDOS");

        if(!pkg_index_add(index, &e)) return fail(error, error_size, line, "there is not enough memory");
    }

    if(line == 0) return fail(error, error_size, 1, "the index is empty");

    return true;
}