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
 * @file config.c
 * @brief The lines of CONFIG.SYS and AUTOEXEC.BAT that load a driver an upgrade of DOS64 renamed: SMB.SYS, which became
 * the file system driver SMB.IFS (D392).
 *
 * A CONFIG.SYS line DEVICE=, DEVICEHIGH= or HIDEVICE= of SMB.SYS becomes an IFS= line of SMB.IFS in the same
 * directory, its parameters, its ?"prompt" and its MS-DOS 6 '?' kept and its upper memory options dropped, which IFS=
 * has none of; an AUTOEXEC.BAT line of DEVLOAD naming SMB.SYS names SMB.IFS. Every other line, and every line's end,
 * stays as it was.
 */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#include "pkg.h"

/** A driver an upgrade renamed: its old file name, and the new one. */
typedef struct
{
    const char *was, *now;
} renamed_driver;

static const renamed_driver renamed[] = {
    {"SMB.SYS", "SMB.IFS"}
};

#define RENAMED (sizeof(renamed) / sizeof(renamed[0]))

static bool blank(char c) { return c == ' ' || c == '\t'; }

/** The driver a path names, when it is one renamed: its entry, or NULL. */
static const renamed_driver *renamed_of(const char *path, size_t length)
{
    size_t base = length;

    while(base && path[base - 1] != '\\' && path[base - 1] != '/' && path[base - 1] != ':') base--;

    for(size_t i = 0; i < RENAMED; i++)
        if(length - base == strlen(renamed[i].was) && !dos64_strnicmp(path + base, renamed[i].was, length - base))
            return &renamed[i];

    return NULL;
}

/** Whether a word is a directive that loads a device driver. */
static bool device_directive(const char *word, size_t length)
{
    static const char *const names[] = {"DEVICE", "DEVICEHIGH", "HIDEVICE"};

    for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if(length == strlen(names[i]) && !dos64_strnicmp(word, names[i], length)) return true;

    return false;
}

/** Whether a word is one of DEVICEHIGH's options that only place the driver in upper memory. */
static bool high_option(const char *word, size_t length)
{
    if(length >= 3 && word[0] == '/' && (word[1] | 0x20) == 'l' && word[2] == ':') return true;
    if(length == 2 && word[0] == '/' && (word[1] | 0x20) == 's') return true;

    return length >= 5 && !dos64_strnicmp(word, "SIZE=", 5);
}

/** Appends @p length bytes to @p out at @p *used. */
static void put(char *out, size_t *used, const char *text, size_t length)
{
    memcpy(out + *used, text, length);
    *used += length;
}

/** Puts @p path with its file name, a renamed driver's, as the new one, keeping the directory. */
static void put_renamed(char *out, size_t *used, const char *path, size_t length, const renamed_driver *driver)
{
    size_t base = length - strlen(driver->was);

    put(out, used, path, base);
    put(out, used, driver->now, strlen(driver->now));
}

/** A CONFIG.SYS line, without its end, as it is after the upgrade: false when it stays. */
static bool config_line(const char *line, size_t length, char *out, size_t *used)
{
    size_t at = 0;

    while(at < length && blank(line[at])) at++;

    // DR-DOS's ?"prompt" before the directive.
    if(at < length && line[at] == '?')
    {
        at++;

        if(at < length && line[at] == '"')
        {
            while(++at < length && line[at] != '"') {}

            if(at < length) at++;
        }

        while(at < length && blank(line[at])) at++;
    }

    size_t word = at;

    while(at < length && ((line[at] | 0x20) >= 'a' && (line[at] | 0x20) <= 'z')) at++;

    if(!device_directive(line + word, at - word)) return false;

    bool ask = at < length && line[at] == '?';

    if(ask) at++;

    while(at < length && blank(line[at])) at++;

    if(at >= length || line[at] != '=') return false;

    at++;

    // The upper memory options, which IFS= has none of.
    for(;;)
    {
        while(at < length && blank(line[at])) at++;

        size_t end = at;

        while(end < length && !blank(line[end])) end++;

        if(end == at || !high_option(line + at, end - at)) break;

        at = end;
    }

    size_t path = at;

    while(at < length && !blank(line[at])) at++;

    const renamed_driver *driver = renamed_of(line + path, at - path);

    if(!driver) return false;

    put(out, used, line, word);
    put(out, used, ask ? "IFS?=" : "IFS=", ask ? 5 : 4);
    put_renamed(out, used, line + path, at - path, driver);
    put(out, used, line + at, length - at);
    return true;
}

/** An AUTOEXEC.BAT line, without its end, as it is after the upgrade: false when it stays. */
static bool autoexec_line(const char *line, size_t length, char *out, size_t *used)
{
    size_t at = 0;

    while(at < length && (blank(line[at]) || line[at] == '@')) at++;

    size_t word = at;

    while(at < length && !blank(line[at])) at++;

    size_t name = word;

    // DEVLOAD, or a path to it.
    for(size_t i = word; i < at; i++)
        if(line[i] == '\\' || line[i] == '/' || line[i] == ':') name = i + 1;

    size_t name_length = at - name;

    if(name_length >= 4 && !dos64_strnicmp(line + at - 4, ".COM", 4)) name_length -= 4;

    if(name_length != 7 || dos64_strnicmp(line + name, "DEVLOAD", 7)) return false;

    // The first of its words that is not a switch is the driver.
    for(;;)
    {
        while(at < length && blank(line[at])) at++;

        size_t end = at;

        while(end < length && !blank(line[end])) end++;

        if(end == at) return false;

        if(line[at] == '/')
        {
            at = end;
            continue;
        }

        const renamed_driver *driver = renamed_of(line + at, end - at);

        if(!driver) return false;

        put(out, used, line, at);
        put_renamed(out, used, line + at, end - at, driver);
        put(out, used, line + end, length - end);
        return true;
    }
}

char *pkg_rename_drivers(const char *text, size_t size, bool autoexec, size_t *out_size, unsigned *changed)
{
    // A line never grows by more than the longest new name and IFS?=.
    char *out = malloc(size * 2 + 16);

    *changed = 0;

    if(!out) return NULL;

    size_t used = 0;

    for(size_t at = 0; at < size;)
    {
        size_t length = 0;

        while(at + length < size && text[at + length] != '\r' && text[at + length] != '\n') length++;

        size_t end = at + length;

        while(end < size && (text[end] == '\r' || text[end] == '\n') && end - at - length < 2) end++;

        if(autoexec ? autoexec_line(text + at, length, out, &used) : config_line(text + at, length, out, &used))
            (*changed)++;
        else
            put(out, &used, text + at, length);

        put(out, &used, text + at + length, end - at - length);
        at = end;
    }

    *out_size = used;
    return out;
}

/** Rewrites @p name of DOS64's drive: the lines changed, 0 when none was, -1 when it cannot be read or written. */
static int rename_in(const pkg_state *s, const char *name, bool autoexec)
{
    char path[16];

    snprintf(path, sizeof(path), "%c:\\%s", s->drive, name);

    FILE *in = fopen(path, "rb");

    if(!in) return 0;

    fseek(in, 0, SEEK_END);

    long  length = ftell(in);
    char *text   = length >= 0 ? malloc((size_t)length + 1) : NULL;

    fseek(in, 0, SEEK_SET);

    if(!text || fread(text, 1, (size_t)length, in) != (size_t)length)
    {
        fclose(in);
        free(text);
        return -1;
    }

    fclose(in);

    size_t   size;
    unsigned changed;
    char    *out = pkg_rename_drivers(text, (size_t)length, autoexec, &size, &changed);

    free(text);

    if(!out) return -1;

    if(!changed)
    {
        free(out);
        return 0;
    }

    FILE *file = fopen(path, "wb");
    bool  ok   = file && fwrite(out, 1, size, file) == size;

    if(file && fclose(file) != 0) ok = false;

    free(out);
    return ok ? (int)changed : -1;
}

int pkg_renamed_drivers(const pkg_state *s, int results[2])
{
    results[0] = rename_in(s, "CONFIG.SYS", false);
    results[1] = rename_in(s, "AUTOEXEC.BAT", true);
    return results[0] > 0 || results[1] > 0;
}