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
 * @file autoexec.c
 * @brief The packages' directories on the search path, which is AUTOEXEC.BAT's to set (D214): PKG adds the line of
 * FreeDOS's \FREEDOS\BIN when a FreeDOS package is installed, and that of the additional programs' \APPS\BIN when one
 * of them is (D247), and takes each out when none is left.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>

#include "pkg.h"

/** Whether @p line, without its end, is the line that adds @p directory, PKG's or the user's own. */
static bool path_line(const char *line, size_t length, char drive, const char *directory)
{
    char wanted[2][48];

    snprintf(wanted[0], sizeof(wanted[0]), "PATH %%PATH%%;%c:\\%s", drive, directory);
    snprintf(wanted[1], sizeof(wanted[1]), "SET PATH=%%PATH%%;%c:\\%s", drive, directory);

    while(length && (*line == ' ' || *line == '\t' || *line == '@')) line++, length--;

    while(length && (line[length - 1] == ' ' || line[length - 1] == '\t')) length--;

    for(int i = 0; i < 2; i++)
        if(length == strlen(wanted[i]) && !dos64_strnicmp(line, wanted[i], length)) return true;

    return false;
}

/** Whether @p path, a file of a package, is in \APPS\BIN. */
static bool in_apps_bin(const char *path)
{
    if(*path == '\\' || *path == '/') path++;

    if(dos64_strnicmp(path, "APPS", 4) || (path[4] != '\\' && path[4] != '/')) return false;

    return !dos64_strnicmp(path + 5, "BIN", 3) && (path[8] == '\\' || path[8] == '/');
}

/** Adds the line that puts @p directory on the PATH, or takes it out, as @p wanted says; as pkg_freedos_path. */
static int search_path(const pkg_state *s, const char *directory, bool wanted)
{
    char path[16];

    snprintf(path, sizeof(path), "%c:\\AUTOEXEC.BAT", s->drive);

    // The file as it is, lines and ends kept.
    FILE  *in   = fopen(path, "rb");
    char  *text = NULL;
    size_t size = 0;

    if(in)
    {
        fseek(in, 0, SEEK_END);

        long length = ftell(in);

        fseek(in, 0, SEEK_SET);
        text = malloc(length > 0 ? (size_t)length + 1 : 1);

        if(!text || fread(text, 1, (size_t)length, in) != (size_t)length)
        {
            fclose(in);
            free(text);
            return -1;
        }

        size       = (size_t)length;
        text[size] = '\0';
        fclose(in);
    }

    // Whether the line is there, and the file without it.
    bool   there = false;
    char  *kept  = malloc(size + 64);
    size_t used  = 0;

    if(!kept)
    {
        free(text);
        return -1;
    }

    for(size_t at = 0; at < size;)
    {
        size_t length = strcspn(text + at, "\r\n"), end = at + length;

        while(end < size && (text[end] == '\r' || text[end] == '\n') && end - at - length < 2) end++;

        if(path_line(text + at, length, s->drive, directory))
            there = true;
        else
        {
            memcpy(kept + used, text + at, end - at);
            used += end - at;
        }

        at = end;
    }

    free(text);

    if(there == wanted)
    {
        free(kept);
        return 0;
    }

    // Added at the end, after a line's end for the last line when it has none.
    if(wanted)
    {
        if(used && kept[used - 1] != '\n') used += (size_t)sprintf(kept + used, "\r\n");

        used += (size_t)sprintf(kept + used, "PATH %%PATH%%;%c:\\%s\r\n", s->drive, directory);
    }

    // A file left with nothing in it, which PKG made for the line, goes.
    bool blank = true;

    for(size_t i = 0; i < used && blank; i++) blank = kept[i] == '\r' || kept[i] == '\n' || kept[i] == ' ';

    if(blank)
    {
        free(kept);
        return dos64_delete(path) >= 0 ? 2 : -1;
    }

    FILE *out = fopen(path, "wb");
    bool  ok  = out && fwrite(kept, 1, used, out) == used;

    if(out && fclose(out) != 0) ok = false;

    free(kept);
    return ok ? (wanted ? 1 : 2) : -1;
}

int pkg_freedos_path(const pkg_state *s)
{
    bool wanted = false;

    for(uint32_t i = 0; i < s->db.count && !wanted; i++) wanted = s->db.records[i].kind == PKG_KIND_FREEDOS;

    return search_path(s, "FREEDOS\\BIN", wanted);
}

int pkg_apps_path(const pkg_state *s)
{
    bool wanted = false;

    for(uint32_t i = 0; i < s->db.count && !wanted; i++)
    {
        const pkg_record *r = &s->db.records[i];

        if(r->kind == PKG_KIND_FREEDOS) continue;

        for(uint32_t f = 0; f < r->manifest.file_count && !wanted; f++) wanted = in_apps_bin(r->manifest.files[f].path);
    }

    return search_path(s, "APPS\\BIN", wanted);
}