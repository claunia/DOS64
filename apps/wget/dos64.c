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
 * @file dos64.c
 * @brief What WGET.EXE's port to DOS64 adds to Wget, and what it takes from gnulib's larger modules, written for DOS64.
 *
 * Wget's version strings, which its Makefile writes; files' details and times for DOS64's sections of Wget's sources
 * (dos64port.h); DOS's wildcards for Wget's patterns; WGET.EXE's directory, Wget's home on DOS64 and where wget.ini
 * is; a password typed unseen, and --use-askpass's program run through COMMAND.COM; and gnulib's quote(),
 * quotearg_style() and xalloc_die(), whose own need the multibyte functions and error() of gnulib's replacements, kept
 * simple: names are quoted in '', and escape_quoting_style turns control characters into octal escapes.
 */

#include <config.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dos64port.h"
#include "quotearg.h"

const char *version_string     = "1.25.0";
const char *compilation_string = "";
const char *link_string        = "";

time_t dos64_wget_time(const dos64_time *time)
{
    struct tm fields = {0};

    fields.tm_year  = time->year - 1900;
    fields.tm_mon   = time->month - 1;
    fields.tm_mday  = time->day;
    fields.tm_hour  = time->hour;
    fields.tm_min   = time->minute;
    fields.tm_sec   = time->second;
    fields.tm_isdst = -1;
    return mktime(&fields);
}

dos64_time dos64_wget_local(time_t seconds)
{
    struct tm  fields;
    dos64_time local = {0};

    if(localtime_r(&seconds, &fields))
        local = (dos64_time){(uint16_t)(fields.tm_year + 1900),
                             (uint8_t)(fields.tm_mon + 1),
                             (uint8_t)fields.tm_mday,
                             (uint8_t)fields.tm_hour,
                             (uint8_t)fields.tm_min,
                             (uint8_t)fields.tm_sec,
                             0};
    return local;
}

/** The length of the part of @p path up to its next separator. */
static size_t part_length(const char *path)
{
    size_t length = 0;

    while(path[length] && path[length] != '/' && path[length] != '\\') length++;

    return length;
}

bool dos64_wget_match(const char *pattern, const char *name, bool pathname)
{
    char pattern_part[DOS64_NAME_MAX * 4], name_part[DOS64_NAME_MAX * 4];

    if(!pathname) return dos64_match_name(pattern, name) == 1;

    for(;;)
    {
        size_t pattern_length = part_length(pattern), name_length = part_length(name);

        if(pattern_length >= sizeof(pattern_part) || name_length >= sizeof(name_part)) return false;

        memcpy(pattern_part, pattern, pattern_length);
        pattern_part[pattern_length] = 0;
        memcpy(name_part, name, name_length);
        name_part[name_length] = 0;

        if(dos64_match_name(pattern_part, name_part) != 1) return false;

        pattern += pattern_length;
        name += name_length;

        // Both end together, or both go on to their next part.
        if(!*pattern || !*name) return !*pattern && !*name;

        pattern++;
        name++;
    }
}

bool dos64_wget_info(const char *name, dos64_file_info *info) { return dos64_get_info(name, info) >= 0; }

bool dos64_wget_regular(const dos64_file_info *info)
{ return info->drive != 0xFF && !(info->attributes & (DOS64_ATTR_DIRECTORY | DOS64_ATTR_VOLUME)); }

bool dos64_wget_directory_p(const dos64_file_info *info) { return (info->attributes & DOS64_ATTR_DIRECTORY) != 0; }

char *dos64_wget_directory(void)
{
    const char *program   = dos64_get_pib()->program;
    const char *last      = strrchr(program, '\\');
    size_t      length    = last ? (size_t)(last - program) : 0;
    char       *directory = malloc(length + 2);

    if(!directory) return NULL;

    if(!length) return strcpy(directory, ".");

    memcpy(directory, program, length);
    directory[length] = 0;
    return directory;
}

/** Ring of buffers, as quotearg's results stay valid for a few calls. */
static char *slot(int n, size_t size)
{
    static char  *slots[8];
    static size_t sizes[8];
    int           i = n & 7;

    if(sizes[i] < size)
    {
        char *bigger = realloc(slots[i], size);

        if(!bigger) abort();

        slots[i] = bigger;
        sizes[i] = size;
    }

    return slots[i];
}

char *quotearg_n_style(int n, enum quoting_style style, char const *arg)
{
    size_t length = strlen(arg);
    char  *out = slot(n, length * 4 + 3), *o = out;

    if(style != escape_quoting_style) *o++ = '\'';

    for(const unsigned char *c = (const unsigned char *)arg; *c; c++)
        if(style != escape_quoting_style)
            *o++ = (char)*c;
        else if(*c == '\\')
            o += sprintf(o, "\\\\");
        else if(*c < ' ' || *c == 127)
            o += sprintf(o, "\\%03o", *c);
        else
            *o++ = (char)*c;

    if(style != escape_quoting_style) *o++ = '\'';

    *o = 0;
    return out;
}

char *quotearg_style(enum quoting_style style, char const *arg) { return quotearg_n_style(0, style, arg); }

char const *quote_n(int n, char const *arg) { return quotearg_n_style(n, locale_quoting_style, arg); }

char const *quote(char const *arg) { return quote_n(0, arg); }

/** The temporary files to delete, one after the other, each with its terminator. */
static char  *temporaries;
static size_t temporaries_length;

void dos64_wget_temporaries_delete(void)
{
    size_t kept = 0;

    for(size_t at = 0; at < temporaries_length;)
    {
        size_t length = strlen(temporaries + at) + 1;

        // Still open: kept for later.
        if(dos64_delete(temporaries + at) == -DOS64_E_SHARING_VIOLATION)
        {
            memmove(temporaries + kept, temporaries + at, length);
            kept += length;
        }

        at += length;
    }

    temporaries_length = kept;
}

void dos64_wget_temporary(const char *name)
{
    static bool registered;
    size_t      length = strlen(name) + 1;
    char       *grown  = realloc(temporaries, temporaries_length + length);

    if(!grown) return;

    if(!registered) registered = atexit(dos64_wget_temporaries_delete) == 0;

    temporaries = grown;
    memcpy(temporaries + temporaries_length, name, length);
    temporaries_length += length;
}

time_t dos64_wget_utc(const struct tm *fields)
{
    // Days since 1970-01-01 of a date of the proleptic Gregorian calendar.
    long long year  = fields->tm_year + 1900LL + fields->tm_mon / 12;
    int       month = fields->tm_mon % 12;

    if(month < 0)
    {
        month += 12;
        year--;
    }

    year -= month < 2;

    long long era  = (year >= 0 ? year : year - 399) / 400;
    long long yoe  = year - era * 400;
    long long doy  = (153 * (month + (month > 1 ? -2 : 10)) + 2) / 5 + fields->tm_mday - 1;
    long long doe  = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    long long days = era * 146097 + doe - 719468;

    return (time_t)(days * 86400 + fields->tm_hour * 3600 + fields->tm_min * 60 + fields->tm_sec);
}

char *dos64_wget_password(void)
{
    size_t length = 0, size = 64;
    char  *line = malloc(size);

    if(!line) return NULL;

    for(;;)
    {
        int key = (int)(dos64_console_read(0) & 0xFF);

        if(key == '\r' || key == '\n') break;

        if(key == 0)
            dos64_console_read(0);  // An extended key's scan code.
        else if(key == 8)
        {
            if(length) length--;
        }
        else if(key >= ' ')
        {
            if(length + 1 == size)
            {
                char *bigger = realloc(line, size * 2);

                if(!bigger) break;

                line = bigger;
                size *= 2;
            }

            line[length++] = (char)key;
        }
    }

    line[length] = 0;
    fputc('\n', stderr);
    return line;
}

char *dos64_wget_ask(const char *program, const char *question)
{
    const char *shell = getenv("COMSPEC");
    const char *dir   = getenv("TEMP");
    char        name[1024], *command, *answer = NULL;
    FILE       *file;

    if(!dir) dir = getenv("TMP");

    if(!dir) dir = ".";

    snprintf(name, sizeof(name), "%s%sWGASK%03X.TMP", dir, *dir && !strchr("\\/:", dir[strlen(dir) - 1]) ? "\\" : "",
             (unsigned)(dos64_ticks() & 0xFFF));

    command = malloc(strlen(program) + strlen(question) + strlen(name) + 16);

    if(!command) return NULL;

    sprintf(command, "/C %s \"%s\" > %s", program, question, name);

    int64_t ran = dos64_exec(shell ? shell : "C:\\COMMAND.COM", command, NULL, 0);

    free(command);

    if(ran < 0)
    {
        errno = dos64_to_errno(ran);
        dos64_delete(name);
        return NULL;
    }

    if((file = fopen(name, "r")) != NULL)
    {
        char line[1024];

        if(fgets(line, sizeof(line), file))
        {
            line[strcspn(line, "\r\n")] = 0;
            answer                      = strdup(line);
        }
        else
            errno = EIO;

        fclose(file);
    }

    dos64_delete(name);
    return answer;
}

/** gnulib's, as error() would say it. */
void xalloc_die(void)
{
    fputs("wget: memory exhausted\n", stderr);
    exit(EXIT_FAILURE);
}