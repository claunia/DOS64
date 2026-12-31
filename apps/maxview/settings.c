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
 * @file settings.c
 * @brief MAXVIEW.INI: the preferences, the windows and the programs list, in the layout of ViewMAX's
 *        VIEWMAX.INI. The colour scheme is not here: the theme is system-wide, kept in SAPPHIRE.INI (D269).
 *
 * [Prefs] has ViewMAX's keys; [Window1], [Window2] and so on its Tree, View, Sort, Path and Wildcards, and
 * MAXVIEW's Full; [Programs] its lines (apps.c). A line that starts with # is a comment, as in VIEWMAX.INI; a #
 * in a value is the value's own.
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "settings.h"

static bool same(const char *a, const char *b)
{
    for(; *a && *b; a++, b++)
        if(toupper((unsigned char)*a) != toupper((unsigned char)*b)) return false;

    return *a == *b;
}

/** Whether @p a begins with @p b, letter case aside. */
static bool begins(const char *a, const char *b)
{
    for(; *b; a++, b++)
        if(toupper((unsigned char)*a) != toupper((unsigned char)*b)) return false;

    return true;
}

/** ViewMAX's Sort numbers: name, date, size, type. */
static const item_order sorts[4] = {ORDER_NAME, ORDER_DATE, ORDER_SIZE, ORDER_TYPE};

static void read_window(view_state *w, const char *key, const char *value)
{
    int n = atoi(value);

    if(same(key, "Tree"))
        w->split = n != 0;
    else if(same(key, "TreeWidth"))
        w->tree_w = n > 0 ? n : 0;
    else if(same(key, "View"))
        w->text = n == 1;
    else if(same(key, "Sort"))
        w->order = sorts[n & 3];
    else if(same(key, "Full"))
        w->full = n != 0;
    else if(same(key, "Wildcards"))
        snprintf(w->wildcard, sizeof(w->wildcard), "%s", value);
    else if(same(key, "Path"))
    {
        // ~ is the drives; else a folder, its wildcard after its last backslash, as C:\DOS64\*.*.
        w->drives = !strcmp(value, "~");

        if(w->drives) return;

        const char *slash = strrchr(value, '\\');
        size_t      n2    = slash ? (size_t)(slash - value) : strlen(value);

        if(n2 == 2 && value[1] == ':') n2 = 3;  // C:\ keeps its backslash.

        snprintf(w->path, sizeof(w->path), "%.*s", (int)n2, value);
    }
}

void settings_read(const char *text, size_t length, settings *s)
{
    char   section[32] = "", line[512];
    bool   programs = false, groups_seen = false;
    size_t at = 0;

    while(at < length)
    {
        size_t end = at;

        while(end < length && text[end] != '\n') end++;

        size_t n = end - at < sizeof(line) - 1 ? end - at : sizeof(line) - 1;

        memcpy(line, text + at, n);
        line[n] = '\0';
        at      = end + 1;

        // The blanks at both ends; a line that starts with # is a comment. A # further on is the value's own, as a
        // shortcut named "Game #1" or a folder C:\C#: the writer keeps values as they are.
        char *p = line;

        while(*p == ' ' || *p == '\t') p++;

        if(*p == '#') continue;

        size_t len = strlen(p);

        while(len && (p[len - 1] == ' ' || p[len - 1] == '\t' || p[len - 1] == '\r')) p[--len] = '\0';

        if(!*p) continue;

        if(*p == '[')
        {
            char *close = strchr(p, ']');

            snprintf(section, sizeof(section), "%.*s", close ? (int)(close - p - 1) : 0, p + 1);
            continue;
        }

        if(same(section, "Programs"))
        {
            app a;

            if(!s->apps || !apps_parse(p, &a)) continue;

            if(!programs)
            {
                s->apps->count = 0;
                programs       = true;
            }

            if(s->apps->count < APPS_MAX) s->apps->list[s->apps->count++] = a;

            continue;
        }

        char *eq = strchr(p, '=');

        if(!eq) continue;

        *eq         = '\0';
        char *value = eq + 1;
        char *key   = p;

        for(size_t k = strlen(key); k && (key[k - 1] == ' ' || key[k - 1] == '\t'); k--) key[k - 1] = '\0';

        while(*value == ' ' || *value == '\t') value++;

        int number = atoi(value);

        if(same(section, "Prefs"))
        {
            if(same(key, "ConfirmDeletes"))
                s->prefs.confirm_deletes = number != 0;
            else if(same(key, "ConfirmCopies"))
                s->prefs.confirm_copies = number != 0;
            else if(same(key, "ConfirmOverwrites"))
                s->prefs.confirm_overwrites = number != 0;
            else if(same(key, "ClicksSpeed"))
                s->prefs.double_click = number < 0 ? 1 : number > 4 ? 5 : number + 1;
            else if(same(key, "MenuKind"))
                s->click_menus = number == 1;
            else if(same(key, "AutoSave"))
                s->prefs.save_on_exit = number != 0;
            else if(same(key, "Sound"))
                s->prefs.sound = number != 0;
        }
        else if(begins(section, "Window") && section[6] >= '0' && section[6] <= '9')
        {
            int idx = atoi(section + 6) - 1;

            if(idx < 0 || idx >= VIEW_MAX_WINDOWS) continue;

            view_state *w = &s->windows[idx];

            if(!s->have_windows)
            {
                memset(s->windows, 0, sizeof(s->windows));

                for(int k = 0; k < VIEW_MAX_WINDOWS; k++)
                    snprintf(s->windows[k].wildcard, sizeof(s->windows[k].wildcard), "*.*");

                s->have_windows = true;
                s->nwindows     = 0;
            }

            if(idx >= s->nwindows) s->nwindows = idx + 1;

            read_window(w, key, value);
        }
        else if(begins(section, "Group"))
        {
            /* The file's groups replace the first-start ones, as its programs replace the defaults. */
            if(!s->groups) continue;

            if(!groups_seen)
            {
                s->groups->count = 0;
                groups_seen      = true;
                s->have_groups   = true;
            }

            groups_parse_key(s->groups, section, key, value);
        }
    }
}

/** Appends to a buffer, remembering when it ran out. */
typedef struct
{
    char  *out;
    size_t size, length;
    bool   full;
} writer;

static void put(writer *w, const char *format, ...)
{
    va_list args;

    va_start(args, format);

    int n = vsnprintf(w->out + w->length, w->length < w->size ? w->size - w->length : 0, format, args);

    va_end(args);

    if(n < 0 || w->length + (size_t)n >= w->size)
        w->full = true;
    else
        w->length += (size_t)n;
}

size_t settings_write(const settings *s, char *out, size_t size)
{
    writer w = {out, size, 0, false};

    put(&w, "# MAXVIEW's settings, in the layout of ViewMAX's VIEWMAX.INI.\r\n\r\n[Prefs]\r\n");
    put(&w, "ConfirmDeletes=%d\r\nConfirmCopies=%d\r\nClicksSpeed=%d\r\nConfirmOverwrites=%d\r\n",
        s->prefs.confirm_deletes, s->prefs.confirm_copies, s->prefs.double_click - 1, s->prefs.confirm_overwrites);
    put(&w, "MenuKind=%d\r\nAutoSave=%d\r\nSound=%d\r\n", s->click_menus, s->prefs.save_on_exit, s->prefs.sound);

    for(int i = 0; i < s->nwindows && s->have_windows; i++)
    {
        const view_state *v    = &s->windows[i];
        int               sort = 0;

        for(int k = 0; k < 4; k++)
            if(sorts[k] == v->order) sort = k;

        put(&w, "\r\n[Window%d]\r\nTree=%d\r\nView=%d\r\nSort=%d\r\nFull=%d\r\n", i + 1, v->split, v->text ? 1 : 2,
            sort, v->full);

        if(v->tree_w > 0) put(&w, "TreeWidth=%d\r\n", v->tree_w);

        if(v->drives)
            put(&w, "Path=~\r\n");
        else
            put(&w, "Path=%s%s%s\r\n", v->path, v->path[0] && v->path[strlen(v->path) - 1] == '\\' ? "" : "\\",
                v->wildcard);

        put(&w, "Wildcards=%s\r\n", v->wildcard);
    }

    if(s->apps)
    {
        put(&w, "\r\n[Programs]\r\n");

        for(int i = 0; i < s->apps->count; i++)
        {
            char line[APPS_NAME + 64];

            apps_format(&s->apps->list[i], line, sizeof(line));
            put(&w, "%s\r\n", line);
        }
    }

    if(s->groups)
        for(int i = 0; i < s->groups->count; i++)
        {
            const group *g = &s->groups->list[i];

            if(!g->name[0]) continue;

            put(&w, "\r\n[Group%d]\r\nName=%s\r\n", i + 1, g->name);

            for(int k = 0; k < g->count; k++)
            {
                char line[SHORTCUT_LABEL + SHORTCUT_COMMAND + 2];

                groups_format_shortcut(&g->shortcut[k], line, sizeof(line));
                put(&w, "Shortcut%d=%s\r\n", k + 1, line);
            }
        }

    return w.full ? 0 : w.length;
}