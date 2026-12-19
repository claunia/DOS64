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
 * @brief MAXVIEW.INI: the preferences, the windows, the programs list and the colour sets, in the layout of
 *        ViewMAX's VIEWMAX.INI.
 *
 * [Prefs] has ViewMAX's keys; [Window1] and [Window2] its Tree, View, Sort, Path and Wildcards, and MAXVIEW's Full;
 * [Programs] its lines (apps.c); [Colors] its colour sets, each a ColorSetN="name" line and its six parts' lines.
 * A # starts a comment, as in VIEWMAX.INI.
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

/** Whether @p a starts with @p prefix, whatever their case. */
static bool starts(const char *a, const char *prefix)
{
    for(; *prefix; a++, prefix++)
        if(toupper((unsigned char)*a) != toupper((unsigned char)*prefix)) return false;

    return true;
}

/** ViewMAX's Sort numbers: name, date, size, type. */
static const item_order sorts[4] = {ORDER_NAME, ORDER_DATE, ORDER_SIZE, ORDER_TYPE};

static bool read_fill(const char *value, scheme_fill *f)
{
    int a, b, c, d;

    if(sscanf(value, "%d , %d , %d , %d", &a, &b, &c, &d) != 4) return false;

    *f = (scheme_fill){(uint8_t)(a & 15), (uint8_t)(b & 15), (uint8_t)(c & 3), (uint8_t)d};
    return true;
}

static void read_window(view_state *w, const char *key, const char *value)
{
    int n = atoi(value);

    if(same(key, "Tree"))
        w->split = n != 0;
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
    int    set = -1, current = -1;
    bool   programs = false, colours = false;
    size_t at = 0;

    while(at < length)
    {
        size_t end = at;

        while(end < length && text[end] != '\n') end++;

        size_t n = end - at < sizeof(line) - 1 ? end - at : sizeof(line) - 1;

        memcpy(line, text + at, n);
        line[n] = '\0';
        at      = end + 1;

        // The comment, then the blanks at both ends.
        char *hash = strchr(line, '#');

        if(hash) *hash = '\0';

        char *p = line;

        while(*p == ' ' || *p == '\t') p++;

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
        else if(same(section, "Window1") || same(section, "Window2"))
        {
            view_state *w = &s->windows[section[6] - '1'];

            if(!s->have_windows)
            {
                memset(s->windows, 0, sizeof(s->windows));
                snprintf(s->windows[0].wildcard, sizeof(s->windows[0].wildcard), "*.*");
                snprintf(s->windows[1].wildcard, sizeof(s->windows[1].wildcard), "*.*");
                s->have_windows = true;
            }

            read_window(w, key, value);
        }
        else if(same(section, "Colors") && s->schemes)
        {
            if(same(key, "CurrentColor"))
                current = number;
            else if(starts(key, "ColorSet"))
            {
                if(!colours)
                {
                    s->schemes->count = 0;
                    colours           = true;
                }

                set = s->schemes->count < SCHEMES_MAX ? s->schemes->count++ : -1;

                if(set < 0) continue;

                scheme *c = &s->schemes->sets[set];

                // Its name in quotes, and the parts it does not give as Color's.
                scheme_list defaults;

                schemes_defaults(&defaults);
                *c = defaults.sets[1];

                char *name = value;

                if(*name == '"') name++;

                size_t nl = strcspn(name, "\"");

                snprintf(c->name, sizeof(c->name), "%.*s", (int)nl, name);
            }
            else if(set >= 0)
            {
                scheme *c = &s->schemes->sets[set];

                if(same(key, "Name"))
                    read_fill(value, &c->title);
                else if(same(key, "Info"))
                    read_fill(value, &c->info);
                else if(same(key, "Slctdname"))
                    read_fill(value, &c->inactive);
                else if(same(key, "Desktop"))
                    read_fill(value, &c->desktop);
                else if(same(key, "Slider"))
                    read_fill(value, &c->track);
                else if(same(key, "Button"))
                    read_fill(value, &c->face);
            }
        }
    }

    if(s->schemes && current >= 0 && current < s->schemes->count) s->schemes->current = current;
    if(s->schemes && s->schemes->current >= s->schemes->count) s->schemes->current = 0;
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

static void put_fill(writer *w, const char *key, scheme_fill f)
{ put(w, "\t\t%s=\t%d,%d,\t%d,%d\r\n", key, f.foreground, f.background, f.interior, f.style); }

size_t settings_write(const settings *s, char *out, size_t size)
{
    writer w = {out, size, 0, false};

    put(&w, "# MAXVIEW's settings, in the layout of ViewMAX's VIEWMAX.INI.\r\n\r\n[Prefs]\r\n");
    put(&w, "ConfirmDeletes=%d\r\nConfirmCopies=%d\r\nClicksSpeed=%d\r\nConfirmOverwrites=%d\r\n",
        s->prefs.confirm_deletes, s->prefs.confirm_copies, s->prefs.double_click - 1, s->prefs.confirm_overwrites);
    put(&w, "MenuKind=%d\r\nAutoSave=%d\r\nSound=%d\r\n", s->click_menus, s->prefs.save_on_exit, s->prefs.sound);

    for(int i = 0; i < 2 && s->have_windows; i++)
    {
        const view_state *v    = &s->windows[i];
        int               sort = 0;

        for(int k = 0; k < 4; k++)
            if(sorts[k] == v->order) sort = k;

        put(&w, "\r\n[Window%d]\r\nTree=%d\r\nView=%d\r\nSort=%d\r\nFull=%d\r\n", i + 1, v->split, v->text ? 1 : 2,
            sort, v->full);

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

    if(s->schemes)
    {
        put(&w, "\r\n[Colors]\r\nMaxColors=%d\r\nCurrentColor=%d\r\n", s->schemes->count, s->schemes->current);

        for(int i = 0; i < s->schemes->count; i++)
        {
            const scheme *c = &s->schemes->sets[i];

            put(&w, "ColorSet%d=\"%s\"\r\n", i, c->name);
            put_fill(&w, "Name", c->title);
            put_fill(&w, "Info", c->info);
            put_fill(&w, "Slctdname", c->inactive);
            put_fill(&w, "Desktop", c->desktop);
            put_fill(&w, "Slider", c->track);
            put_fill(&w, "Button", c->face);
        }
    }

    return w.full ? 0 : w.length;
}