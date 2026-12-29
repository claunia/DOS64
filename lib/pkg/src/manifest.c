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
 * @file manifest.c
 * @brief Packages' manifests: reading and writing PACKAGE.INI, names, dependencies, versions and SHA-256.
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <mbedtls/sha256.h>

#include <pkg/manifest.h>

void pkg_manifest_init(pkg_manifest *manifest) { memset(manifest, 0, sizeof(*manifest)); }

void pkg_manifest_free(pkg_manifest *manifest)
{
    free(manifest->depends);
    free(manifest->conflicts);
    free(manifest->sources);
    free(manifest->files);
    free(manifest->shortcuts);
    pkg_manifest_init(manifest);
}

static char upper(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }

int pkg_name_compare(const char *a, const char *b)
{
    while(*a && upper(*a) == upper(*b)) a++, b++;

    return (unsigned char)upper(*a) - (unsigned char)upper(*b);
}

bool pkg_name_valid(const char *name)
{
    size_t n = 0;

    for(; name[n]; n++)
    {
        char c = name[n];

        if(!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'))
            return false;
    }

    return n > 0 && n < PKG_NAME_MAX;
}

static bool is_space(char c) { return c == ' ' || c == '\t'; }

/** Copies @p length bytes of @p text into @p out, without the blanks around them; false when they do not fit. */
static bool copy_trimmed(char *out, size_t size, const char *text, size_t length)
{
    while(length && is_space(*text)) text++, length--;

    while(length && is_space(text[length - 1])) length--;

    if(length >= size) return false;

    memcpy(out, text, length);
    out[length] = '\0';
    return true;
}

// ----- Versions

static bool is_digit(char c) { return c >= '0' && c <= '9'; }

static bool is_alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

int pkg_version_compare(const char *a, const char *b)
{
    for(;;)
    {
        while(*a && !is_digit(*a) && !is_alpha(*a) && *a != '~') a++;
        while(*b && !is_digit(*b) && !is_alpha(*b) && *b != '~') b++;

        // '~' sorts before anything, the end included.
        if(*a == '~' || *b == '~')
        {
            if(*a != '~') return 1;
            if(*b != '~') return -1;

            a++, b++;
            continue;
        }

        if(!*a || !*b) return *a ? 1 : *b ? -1 : 0;

        // A number is newer than letters.
        if(is_digit(*a) != is_digit(*b)) return is_digit(*a) ? 1 : -1;

        if(is_digit(*a))
        {
            while(*a == '0') a++;
            while(*b == '0') b++;

            const char *x = a, *y = b;

            while(is_digit(*a)) a++;
            while(is_digit(*b)) b++;

            size_t lx = (size_t)(a - x), ly = (size_t)(b - y);

            if(lx != ly) return lx < ly ? -1 : 1;

            int c = strncmp(x, y, lx);

            if(c) return c < 0 ? -1 : 1;
        }
        else
        {
            while(is_alpha(*a) && is_alpha(*b))
            {
                char x = upper(*a++), y = upper(*b++);

                if(x != y) return x < y ? -1 : 1;
            }

            if(is_alpha(*a) != is_alpha(*b)) return is_alpha(*a) ? 1 : -1;
        }
    }
}

bool pkg_version_satisfies(const char *version, const pkg_dependency *dependency)
{
    if(dependency->relation == PKG_ANY) return true;

    int c = pkg_version_compare(version, dependency->version);

    switch(dependency->relation)
    {
        case PKG_EQUAL:
            return c == 0;
        case PKG_LESS:
            return c < 0;
        case PKG_LESS_EQUAL:
            return c <= 0;
        case PKG_GREATER:
            return c > 0;
        default:
            return c >= 0;
    }
}

// ----- Dependencies

static const struct
{
    const char  *text;
    pkg_relation relation;
} relations[] = {
    {">=", PKG_GREATER_EQUAL},
    {"<=",    PKG_LESS_EQUAL},
    {"==",         PKG_EQUAL},
    { ">",       PKG_GREATER},
    { "<",          PKG_LESS},
    { "=",         PKG_EQUAL},
};

/** Reads one dependency from @p text, @p length bytes. */
static bool parse_one(const char *text, size_t length, pkg_dependency *d)
{
    memset(d, 0, sizeof(*d));

    // The relation, where there is one, splits the name from the version.
    for(size_t i = 0; i < length; i++)
        for(size_t r = 0; r < sizeof(relations) / sizeof(relations[0]); r++)
        {
            size_t n = strlen(relations[r].text);

            if(i + n > length || strncmp(text + i, relations[r].text, n)) continue;

            d->relation = relations[r].relation;

            return copy_trimmed(d->name, sizeof(d->name), text, i) &&
                   copy_trimmed(d->version, sizeof(d->version), text + i + n, length - i - n) && d->version[0] &&
                   pkg_name_valid(d->name);
        }

    return copy_trimmed(d->name, sizeof(d->name), text, length) && pkg_name_valid(d->name);
}

bool pkg_dependencies_parse(const char *text, pkg_dependency **list, uint32_t *count)
{
    *list  = NULL;
    *count = 0;

    for(const char *at = text; *at;)
    {
        const char *comma  = strchr(at, ',');
        size_t      length = comma ? (size_t)(comma - at) : strlen(at);
        size_t      blank  = 0;

        while(blank < length && is_space(at[blank])) blank++;

        if(blank < length)
        {
            pkg_dependency *bigger = realloc(*list, (*count + 1) * sizeof(pkg_dependency));

            if(!bigger) return false;

            *list = bigger;

            if(!parse_one(at, length, &(*list)[*count])) return false;

            (*count)++;
        }
        else if(comma)
            return false;  // An empty item between commas.

        at += length + (comma ? 1 : 0);
    }

    return true;
}

void pkg_dependencies_format(const pkg_dependency *list, uint32_t count, char *out, size_t size)
{
    size_t at = 0;

    out[0] = '\0';

    for(uint32_t i = 0; i < count && at < size; i++)
    {
        const char *relation = "";

        for(size_t r = 0; r < sizeof(relations) / sizeof(relations[0]) && list[i].relation != PKG_ANY; r++)
            if(relations[r].relation == list[i].relation && !*relation && strcmp(relations[r].text, "=="))
                relation = relations[r].text;

        int n = list[i].relation == PKG_ANY ? snprintf(out + at, size - at, "%s%s", i ? ", " : "", list[i].name)
                                            : snprintf(out + at, size - at, "%s%s %s %s", i ? ", " : "", list[i].name,
                                                       relation, list[i].version);

        if(n < 0) break;

        at += (size_t)n;
    }
}

// ----- Hashes

void pkg_sha256(const void *data, size_t size, uint8_t digest[32]) { mbedtls_sha256(data, size, digest, 0); }

void *pkg_sha256_start(void)
{
    mbedtls_sha256_context *c = malloc(sizeof(*c));

    if(!c) return NULL;

    mbedtls_sha256_init(c);
    mbedtls_sha256_starts(c, 0);
    return c;
}

void pkg_sha256_add(void *state, const void *data, size_t size) { mbedtls_sha256_update(state, data, size); }

void pkg_sha256_finish(void *state, uint8_t digest[32])
{
    mbedtls_sha256_finish(state, digest);
    mbedtls_sha256_free(state);
    free(state);
}

void pkg_hex(const uint8_t digest[32], char out[65])
{
    static const char digits[] = "0123456789abcdef";

    for(int i = 0; i < 32; i++)
    {
        out[i * 2]     = digits[digest[i] >> 4];
        out[i * 2 + 1] = digits[digest[i] & 15];
    }

    out[64] = '\0';
}

static int hex_digit(char c)
{
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
}

bool pkg_unhex(const char *text, uint8_t digest[32])
{
    for(int i = 0; i < 32; i++)
    {
        int high = hex_digit(text[i * 2]), low = high < 0 ? -1 : hex_digit(text[i * 2 + 1]);

        if(low < 0) return false;

        digest[i] = (uint8_t)(high << 4 | low);
    }

    return true;
}

// ----- Files

bool pkg_manifest_add_file(pkg_manifest *manifest, const char *path, uint64_t size, const uint8_t sha256[32],
                           bool config)
{
    if(strlen(path) >= PKG_PATH_MAX) return false;

    if(manifest->file_count == manifest->file_capacity)
    {
        uint32_t  capacity = manifest->file_capacity ? manifest->file_capacity * 2 : 64;
        pkg_file *bigger   = realloc(manifest->files, capacity * sizeof(pkg_file));

        if(!bigger) return false;

        manifest->files         = bigger;
        manifest->file_capacity = capacity;
    }

    pkg_file *f = &manifest->files[manifest->file_count++];

    snprintf(f->path, sizeof(f->path), "%s", path);
    f->size   = size;
    f->config = config;
    memcpy(f->sha256, sha256, 32);
    return true;
}

const pkg_file *pkg_manifest_find_file(const pkg_manifest *manifest, const char *path)
{
    for(uint32_t i = 0; i < manifest->file_count; i++)
        if(!pkg_name_compare(manifest->files[i].path, path)) return &manifest->files[i];

    return NULL;
}

// ----- Reading

typedef enum
{
    SECTION_NONE,
    SECTION_PACKAGE,
    SECTION_SOURCES,
    SECTION_GROUPS,
    SECTION_FILES,
    SECTION_OTHER  ///< One a later version may add, passed over.
} section;

static bool fail(char *error, size_t size, unsigned line, const char *what)
{
    if(error) snprintf(error, size, "line %u: %s", line, what);

    return false;
}

/** A key of [Package]; false when its value is wrong. */
static bool package_key(pkg_manifest *m, const char *key, size_t key_length, const char *value, size_t length,
                        const char **what)
{
    static const struct
    {
        const char *key;
        size_t      offset, size;
    } texts[] = {
        {       "Name", offsetof(pkg_manifest,        name),        sizeof(((pkg_manifest *)0)->name)},
        {    "Version", offsetof(pkg_manifest,     version),     sizeof(((pkg_manifest *)0)->version)},
        {      "Title", offsetof(pkg_manifest,       title),       sizeof(((pkg_manifest *)0)->title)},
        {"Description", offsetof(pkg_manifest, description), sizeof(((pkg_manifest *)0)->description)},
        {      "Group", offsetof(pkg_manifest,       group),       sizeof(((pkg_manifest *)0)->group)},
        {   "Licenses", offsetof(pkg_manifest,    licenses),    sizeof(((pkg_manifest *)0)->licenses)},
        { "Repository", offsetof(pkg_manifest,  repository),  sizeof(((pkg_manifest *)0)->repository)},
        {     "Commit", offsetof(pkg_manifest,      commit),      sizeof(((pkg_manifest *)0)->commit)},
    };

    for(size_t i = 0; i < sizeof(texts) / sizeof(texts[0]); i++)
    {
        if(strlen(texts[i].key) != key_length || strncmp(texts[i].key, key, key_length) != 0) continue;

        *what = "the value is too long";
        return copy_trimmed((char *)m + texts[i].offset, texts[i].size, value, length);
    }

    bool depends = key_length == 7 && !strncmp(key, "Depends", 7);

    if(depends || (key_length == 9 && !strncmp(key, "Conflicts", 9)))
    {
        char *text = malloc(length + 1);

        if(!text) return false;

        memcpy(text, value, length);
        text[length] = '\0';

        bool ok = depends ? pkg_dependencies_parse(text, &m->depends, &m->depend_count)
                          : pkg_dependencies_parse(text, &m->conflicts, &m->conflict_count);

        free(text);
        *what = "a dependency is not NAME, or NAME followed by =, <, <=, > or >= and a version";
        return ok;
    }

    // Keys a later version may add are passed over.
    return true;
}

static bool add_source(pkg_manifest *m, const char *path, size_t path_length, const char *commit, size_t length)
{
    pkg_source *bigger = realloc(m->sources, (m->source_count + 1) * sizeof(pkg_source));

    if(!bigger) return false;

    m->sources = bigger;

    pkg_source *s = &m->sources[m->source_count];

    if(!copy_trimmed(s->path, sizeof(s->path), path, path_length) ||
       !copy_trimmed(s->commit, sizeof(s->commit), commit, length))
        return false;

    m->source_count++;
    return true;
}

/** A line of [Files]: the SHA-256, the size, the flags and the path. */
static bool file_line(pkg_manifest *m, const char *line, size_t length)
{
    char               text[PKG_PATH_MAX + 128], hash[65], flags[16];
    uint8_t            digest[32];
    unsigned long long size;
    int                consumed = 0;

    if(length >= sizeof(text)) return false;

    memcpy(text, line, length);
    text[length] = '\0';

    if(sscanf(text, "%64s %llu %15s %n", hash, &size, flags, &consumed) != 3 || !consumed || !text[consumed] ||
       strlen(hash) != 64 || !pkg_unhex(hash, digest) || (strcmp(flags, "-") && strcmp(flags, "c")))
        return false;

    // The path is the rest of the line, blanks inside it kept.
    size_t end = strlen(text);

    while(end > (size_t)consumed && is_space(text[end - 1])) end--;

    text[end] = '\0';

    return pkg_manifest_add_file(m, text + consumed, size, digest, flags[0] == 'c');
}

/** A line of [Groups]: Shortcut=<group>|<label>|<command>, the shortcut a package adds to one of MAXVIEW's program
 *  groups (D470). No field may hold '|' itself, which the separators and MAXVIEW.INI's own format use. */
static bool add_shortcut(pkg_manifest *m, const char *value, size_t length)
{
    const char *first = memchr(value, '|', length);

    if(!first) return false;

    const char *second = memchr(first + 1, '|', length - (size_t)(first + 1 - value));

    if(!second || memchr(second + 1, '|', length - (size_t)(second + 1 - value))) return false;

    pkg_group_shortcut *bigger = realloc(m->shortcuts, (m->shortcut_count + 1) * sizeof(pkg_group_shortcut));

    if(!bigger) return false;

    m->shortcuts = bigger;

    pkg_group_shortcut *s = &m->shortcuts[m->shortcut_count];

    bool ok = copy_trimmed(s->group, sizeof(s->group), value, (size_t)(first - value)) &&
              copy_trimmed(s->label, sizeof(s->label), first + 1, (size_t)(second - first - 1)) &&
              copy_trimmed(s->command, sizeof(s->command), second + 1, length - (size_t)(second + 1 - value)) &&
              s->group[0] && s->label[0] && s->command[0];

    if(ok) m->shortcut_count++;

    return ok;
}

bool pkg_manifest_parse(const char *text, pkg_manifest *manifest, char *error, size_t error_size)
{
    section  in   = SECTION_NONE;
    unsigned line = 0;

    pkg_manifest_init(manifest);

    // A byte order mark is passed over.
    if(!strncmp(text, "\xEF\xBB\xBF", 3)) text += 3;

    for(const char *at = text; *at;)
    {
        const char *end    = strpbrk(at, "\r\n");
        size_t      length = end ? (size_t)(end - at) : strlen(at);
        const char *p      = at;

        line++;
        at += length;

        // The line's end: CR LF, CR or LF.
        if(*at == '\r') at++;

        if(*at == '\n') at++;

        while(length && is_space(*p)) p++, length--;

        if(!length || *p == ';') continue;

        if(*p == '[')
        {
            const char *close = memchr(p, ']', length);

            if(!close) return fail(error, error_size, line, "a section's name has no ]");

            size_t n = (size_t)(close - p - 1);

            in = n == 7 && !strncmp(p + 1, "Package", 7)   ? SECTION_PACKAGE
                 : n == 7 && !strncmp(p + 1, "Sources", 7) ? SECTION_SOURCES
                 : n == 6 && !strncmp(p + 1, "Groups", 6)  ? SECTION_GROUPS
                 : n == 5 && !strncmp(p + 1, "Files", 5)   ? SECTION_FILES
                                                           : SECTION_OTHER;
            continue;
        }

        if(in == SECTION_FILES)
        {
            if(!file_line(manifest, p, length))
                return fail(error, error_size, line, "a file is not its SHA-256, size, flags (- or c) and path");

            continue;
        }

        // A section a later version adds, or that the installed packages' records have, is passed over whole.
        if(in == SECTION_OTHER) continue;

        const char *equals = memchr(p, '=', length);

        if(in == SECTION_NONE || !equals) return fail(error, error_size, line, "a line is not a key and its value");

        size_t key_length = (size_t)(equals - p);

        while(key_length && is_space(p[key_length - 1])) key_length--;

        const char *value   = equals + 1;
        size_t      vlength = length - (size_t)(value - p);
        const char *what    = "there is not enough memory";

        if(in == SECTION_PACKAGE && !package_key(manifest, p, key_length, value, vlength, &what))
            return fail(error, error_size, line, what);

        if(in == SECTION_SOURCES && !add_source(manifest, p, key_length, value, vlength))
            return fail(error, error_size, line, "a source is too long");

        if(in == SECTION_GROUPS)
        {
            if(key_length != 8 || strncmp(p, "Shortcut", 8))
                return fail(error, error_size, line, "a group line is not Shortcut=<group>|<label>|<command>");

            if(!add_shortcut(manifest, value, vlength))
                return fail(error, error_size, line, "a shortcut is not <group>|<label>|<command>, or a field is too long");
        }
    }

    if(!pkg_name_valid(manifest->name))
        return fail(error, error_size, line, "the package's Name is missing or not letters, digits, - and _");

    if(!manifest->version[0]) return fail(error, error_size, line, "the package's Version is missing");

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
    for(;;)
    {
        va_list arguments;

        va_start(arguments, format);

        int n = b->text ? vsnprintf(b->text + b->used, b->size - b->used, format, arguments) : -1;

        va_end(arguments);

        if(n >= 0 && b->used + (size_t)n < b->size)
        {
            b->used += (size_t)n;
            return;
        }

        size_t size   = b->size * 2 + (n > 0 ? (size_t)n : 0) + 4096;
        char  *bigger = realloc(b->text, size);

        if(!bigger)
        {
            b->failed = true;
            return;
        }

        b->text = bigger;
        b->size = size;
    }
}

char *pkg_manifest_format(const pkg_manifest *m)
{
    builder b = {malloc(4096), 0, 4096, false};
    char    depends[PKG_TEXT_MAX * 2], conflicts[PKG_TEXT_MAX * 2];

    if(!b.text) return NULL;

    pkg_dependencies_format(m->depends, m->depend_count, depends, sizeof(depends));
    pkg_dependencies_format(m->conflicts, m->conflict_count, conflicts, sizeof(conflicts));

    add(&b, "[Package]\r\nName=%s\r\nVersion=%s\r\n", m->name, m->version);

    if(m->title[0]) add(&b, "Title=%s\r\n", m->title);
    if(m->description[0]) add(&b, "Description=%s\r\n", m->description);
    if(m->group[0]) add(&b, "Group=%s\r\n", m->group);
    if(m->licenses[0]) add(&b, "Licenses=%s\r\n", m->licenses);
    if(depends[0]) add(&b, "Depends=%s\r\n", depends);
    if(conflicts[0]) add(&b, "Conflicts=%s\r\n", conflicts);
    if(m->repository[0]) add(&b, "Repository=%s\r\n", m->repository);
    if(m->commit[0]) add(&b, "Commit=%s\r\n", m->commit);

    if(m->source_count)
    {
        add(&b, "\r\n[Sources]\r\n");

        for(uint32_t i = 0; i < m->source_count; i++) add(&b, "%s=%s\r\n", m->sources[i].path, m->sources[i].commit);
    }

    if(m->shortcut_count)
    {
        add(&b, "\r\n[Groups]\r\n");

        for(uint32_t i = 0; i < m->shortcut_count; i++)
            add(&b, "Shortcut=%s|%s|%s\r\n", m->shortcuts[i].group, m->shortcuts[i].label, m->shortcuts[i].command);
    }

    add(&b, "\r\n[Files]\r\n");

    for(uint32_t i = 0; i < m->file_count; i++)
    {
        char hash[65];

        pkg_hex(m->files[i].sha256, hash);
        add(&b, "%s %llu %s %s\r\n", hash, (unsigned long long)m->files[i].size, m->files[i].config ? "c" : "-",
            m->files[i].path);
    }

    if(b.failed)
    {
        free(b.text);
        return NULL;
    }

    return b.text;
}