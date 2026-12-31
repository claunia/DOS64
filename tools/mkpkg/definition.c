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
 * @file definition.c
 * @brief mkpkg's package definitions: reading them, and which package owns a staged file.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "definition.h"

static bool is_space(char c) { return c == ' ' || c == '\t'; }

/** Copies @p text, @p length bytes, without the blanks around it; false when it does not fit. */
static bool trimmed(char *out, size_t size, const char *text, size_t length)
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
    snprintf(error, size, "line %u: %s", line, what);
    return false;
}

/** A path as packages keep them: backslashes, none at the end. */
static void normalise(char *path)
{
    for(char *p = path; *p; p++)
        if(*p == '/') *p = '\\';

    size_t n = strlen(path);

    while(n && path[n - 1] == '\\') path[--n] = '\0';
}

/** Adds the path of @p n characters at @p p to the definition's; false when it is too long. */
static bool add_path(mkpkg_definition *d, const char *p, size_t n)
{
    char(*bigger)[PKG_PATH_MAX] = realloc(d->paths, (d->path_count + 1) * sizeof(*d->paths));

    if(!bigger) return false;

    d->paths = bigger;

    if(!trimmed(bigger[d->path_count], PKG_PATH_MAX, p, n)) return false;

    normalise(d->paths[d->path_count++]);
    return true;
}

bool mkpkg_definition_parse(const char *text, const char *version, mkpkg_definition *d, char *error, size_t size)
{
    enum
    {
        NONE,
        PACKAGE,
        PATHS,
        GROUPS,
        LICENSES,
        OTHER
    } in = NONE;

    memset(d, 0, sizeof(*d));

    // [Package]'s lines, with the version, make the manifest.
    char    *manifest = malloc(strlen(text) + strlen(version) + 32);
    unsigned line     = 0;

    if(!manifest) return fail(error, size, 0, "there is not enough memory");

    size_t used = (size_t)sprintf(manifest, "[Package]\nVersion=%s\n", version);

    for(const char *at = text; *at;)
    {
        const char *end = strpbrk(at, "\r\n");
        size_t      n   = end ? (size_t)(end - at) : strlen(at);
        const char *p   = at;

        line++;
        at += n;

        if(*at == '\r') at++;

        if(*at == '\n') at++;

        while(n && is_space(*p)) p++, n--;

        while(n && is_space(p[n - 1])) n--;

        if(!n || *p == ';') continue;

        if(*p == '[')
        {
            in = n == 9 && !strncmp(p, "[Package]", 9)      ? PACKAGE
                 : n == 7 && !strncmp(p, "[Paths]", 7)      ? PATHS
                 : n == 8 && !strncmp(p, "[Groups]", 8)     ? GROUPS
                 : n == 10 && !strncmp(p, "[Licenses]", 10) ? LICENSES
                                                            : OTHER;

            /* [Groups]' header goes into the manifest with its lines, so they land in that section
             * there; [Package]'s own header is the one the manifest starts with. */
            if(in == GROUPS)
            {
                memcpy(manifest + used, p, n);
                used += n;
                manifest[used++] = '\n';
            }

            continue;
        }

        if(in == PACKAGE || in == GROUPS)
        {
            /* [Package]'s and [Groups]' lines go into the manifest as they are, which pkg_manifest_parse
             * below reads and checks. */
            if(in == PACKAGE && n > 8 && !strncmp(p, "Version", 7) && (p[7] == '=' || is_space(p[7])))
            {
                free(manifest);
                return fail(error, size, line, "the version is the build's, and a definition does not give it");
            }

            memcpy(manifest + used, p, n);
            used += n;
            manifest[used++] = '\n';
        }
        else if(in == PATHS)
        {
            if(!add_path(d, p, n))
            {
                free(manifest);
                return fail(error, size, line, "a path is too long");
            }
        }
        else if(in == LICENSES)
        {
            const char *equals = memchr(p, '=', n), *colon = NULL;

            for(const char *c = p + n; c > p && !colon; c--)
                if(c[-1] == ':') colon = c - 1;

            mkpkg_license *bigger = realloc(d->licenses, (d->license_count + 1) * sizeof(mkpkg_license));

            if(bigger) d->licenses = bigger;

            if(!bigger || !equals || !colon || colon < equals)
            {
                free(manifest);
                return fail(error, size, line, "a license is not \"component = SPDX identifier : file\"");
            }

            mkpkg_license *l = &d->licenses[d->license_count];

            if(!trimmed(l->component, sizeof(l->component), p, (size_t)(equals - p)) ||
               !trimmed(l->spdx, sizeof(l->spdx), equals + 1, (size_t)(colon - equals - 1)) ||
               !trimmed(l->file, sizeof(l->file), colon + 1, (size_t)(p + n - colon - 1)) || !l->component[0] ||
               !l->spdx[0] || !l->file[0] || strpbrk(l->component, "\\/:*?\"<>|"))
            {
                free(manifest);
                return fail(error, size, line, "a license's component, identifier or file is missing or wrong");
            }

            d->license_count++;
        }
        else
        {
            free(manifest);
            return fail(error, size, line, "a line is outside [Package], [Paths], [Groups] and [Licenses]");
        }
    }

    manifest[used] = '\0';

    char inner[200];
    bool ok = pkg_manifest_parse(manifest, &d->manifest, inner, sizeof(inner));

    free(manifest);

    if(!ok) return fail(error, size, 0, inner);

    if(!d->license_count) return fail(error, size, line, "the package has no [Licenses]");

    return true;
}

bool mkpkg_definition_add_paths(mkpkg_definition *d, const char *text, char *error, size_t size)
{
    unsigned line = 0;

    for(const char *at = text; *at;)
    {
        size_t n = strcspn(at, "\r\n");

        line++;

        if(n && !add_path(d, at, n)) return fail(error, size, line, "a path is too long");

        at += n;

        if(*at == '\r') at++;

        if(*at == '\n') at++;
    }

    return true;
}

void mkpkg_definition_free(mkpkg_definition *d)
{
    pkg_manifest_free(&d->manifest);
    free(d->paths);
    free(d->licenses);
    memset(d, 0, sizeof(*d));
}

/** Whether @p prefix is @p path or a directory holding it, case ignored. */
static bool holds(const char *prefix, const char *path)
{
    size_t n = strlen(prefix);

    for(size_t i = 0; i < n; i++)
    {
        char a = prefix[i], b = path[i];

        if(a >= 'a' && a <= 'z') a = (char)(a - 32);
        if(b >= 'a' && b <= 'z') b = (char)(b - 32);
        if(a != b) return false;
    }

    return path[n] == '\0' || path[n] == '\\';
}

int mkpkg_owner(const mkpkg_definition *definitions, uint32_t count, const char *path)
{
    int    owner = -1;
    size_t best  = 0;

    for(uint32_t i = 0; i < count; i++)
        for(uint32_t j = 0; j < definitions[i].path_count; j++)
        {
            size_t n = strlen(definitions[i].paths[j]);

            if(n > best && holds(definitions[i].paths[j], path))
            {
                owner = (int)i;
                best  = n;
            }
        }

    return owner;
}

bool mkpkg_paths_distinct(const mkpkg_definition *definitions, uint32_t count, char *error, size_t error_size)
{
    for(uint32_t i = 0; i < count; i++)
        for(uint32_t j = 0; j < definitions[i].path_count; j++)
            for(uint32_t k = i; k < count; k++)
                for(uint32_t l = k == i ? j + 1 : 0; l < definitions[k].path_count; l++)
                    if(!pkg_name_compare(definitions[i].paths[j], definitions[k].paths[l]))
                    {
                        snprintf(error, error_size, "%s and %s both name %s", definitions[i].manifest.name,
                                 definitions[k].manifest.name, definitions[i].paths[j]);
                        return false;
                    }

    return true;
}

void mkpkg_licenses_field(const mkpkg_definition *d, char *out, size_t size)
{
    size_t at = 0;

    out[0] = '\0';

    for(uint32_t i = 0; i < d->license_count; i++)
    {
        bool seen = false;

        for(uint32_t j = 0; j < i && !seen; j++) seen = !strcmp(d->licenses[j].spdx, d->licenses[i].spdx);

        if(seen) continue;

        int n = snprintf(out + at, size - at, "%s%s", at ? ", " : "", d->licenses[i].spdx);

        if(n < 0 || (size_t)n >= size - at) break;

        at += (size_t)n;
    }
}

void mkpkg_license_path(const mkpkg_definition *d, const mkpkg_license *license, char *out, size_t size)
{ snprintf(out, size, "DOS64\\LICENSES\\%s\\%s.TXT", d->manifest.name, license->component); }