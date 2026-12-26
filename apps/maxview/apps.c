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
 * @file apps.c
 * @brief MAXVIEW's programs list: the applications configured, their document types, whether they take parameters,
 *        and the icon sets that show them and their documents.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps.h"
#include "icons.h"
#include "items.h"

static bool same(const char *a, const char *b)
{
    for(; *a && *b; a++, b++)
        if(toupper((unsigned char)*a) != toupper((unsigned char)*b)) return false;

    return *a == *b;
}

void apps_defaults(app_list *l)
{
    static const char *const lines[] = {
        "(P:-1,-1) *.EXE ~",
        "(P:-1,-1) *.COM ~",
        "(P:-1,-1) *.BAT ~",
        "(P:-1,-1) *.BTM ~",
        "(M:-1,-1) *.APP ~",
        "(M:-1,-1) *.ACC ~",
        "(P:15,15) EDIT.EXE *.TXT,*.INI,*.LOG",
        "(P:12,12) REXX.EXE *.REX",
        "(P:12,-1) DEBUG.EXE ~",
    };

    l->count = 0;

    for(size_t i = 0; i < sizeof(lines) / sizeof(lines[0]); i++)
        if(apps_parse(lines[i], &l->list[l->count])) l->count++;
}

app *apps_find(app_list *l, const char *name, bool patterns)
{
    // The last configured first: it is the one that counts.
    for(int i = l->count - 1; i >= 0; i--)
    {
        app *a = &l->list[i];

        if(strpbrk(a->name, "*?") ? patterns && items_match(a->name, name) : same(a->name, name)) return a;
    }

    return NULL;
}

app *apps_for_document(app_list *l, const char *name)
{
    const char *type = items_type(name);

    if(!*type) return NULL;

    for(int i = l->count - 1; i >= 0; i--)
        for(int k = 0; k < l->list[i].type_count; k++)
            if(same(l->list[i].types[k], type)) return &l->list[i];

    return NULL;
}

bool apps_remove(app_list *l, const char *name)
{
    for(int i = 0; i < l->count; i++)
        if(same(l->list[i].name, name))
        {
            memmove(&l->list[i], &l->list[i + 1], (size_t)(l->count - i - 1) * sizeof(app));
            l->count--;
            return true;
        }

    return false;
}

bool apps_configure(app_list *l, const app *a)
{
    apps_remove(l, a->name);

    if(l->count >= APPS_MAX) return false;

    l->list[l->count++] = *a;
    return true;
}

void apps_format(const app *a, char *out, size_t size)
{
    int n = snprintf(out, size, "(%c:%d,%d) %s ", a->parameters ? 'P' : 'M', a->app_icon, a->doc_icon, a->name);

    if(!a->type_count)
    {
        snprintf(out + n, n < (int)size ? size - (size_t)n : 0, "~");
        return;
    }

    for(int k = 0; k < a->type_count && n < (int)size; k++)
        n += snprintf(out + n, size - (size_t)n, "%s*.%s", k ? "," : "", a->types[k]);
}

bool apps_parse(const char *line, app *a)
{
    memset(a, 0, sizeof(*a));

    while(*line == ' ' || *line == '\t') line++;

    // (kind:application icon,document icon): DOS programs only; folders' and GEM programs' lines are left.
    char kind;
    int  used = 0;

    if(sscanf(line, "(%c:%d,%d)%n", &kind, &a->app_icon, &a->doc_icon, &used) != 3 || !used) return false;
    if(!strchr("PpMm", kind)) return false;

    a->parameters = kind == 'P' || kind == 'p';

    if(a->app_icon < 0 || a->app_icon >= ICONS_SETS) a->app_icon = APPS_GENERIC;
    if(a->doc_icon < 0 || a->doc_icon >= ICONS_SETS) a->doc_icon = APPS_GENERIC;

    line += used;

    while(*line == ' ' || *line == '\t') line++;

    size_t n = strcspn(line, " \t");

    if(!n || n >= sizeof(a->name) || (n == 1 && *line == '~')) return false;

    memcpy(a->name, line, n);
    a->name[n] = '\0';
    line += n;

    // The document types, as *.TXT,*.INI, or ~ for none.
    while(*line == ' ' || *line == '\t') line++;

    while(*line && *line != '~' && *line != '#' && a->type_count < APPS_TYPES)
    {
        size_t len = strcspn(line, ", \t\r\n");

        if(len > 2 && line[0] == '*' && line[1] == '.' && len - 2 <= 3)
        {
            memcpy(a->types[a->type_count], line + 2, len - 2);
            a->types[a->type_count][len - 2] = '\0';

            for(char *p = a->types[a->type_count]; *p; p++) *p = (char)toupper((unsigned char)*p);

            a->type_count++;
        }

        line += len;

        if(*line != ',') break;

        line++;
    }

    return true;
}