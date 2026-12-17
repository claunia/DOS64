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
 * @file copy.c
 * @brief Pieces of XCOPY and REPLACE that do not touch files: dates, paths, exclusion lists and restart records.
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <copy/copy.h>

static int fold(char c) { return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : (unsigned char)c; }

int copy_compare_times(const copy_time *a, const copy_time *b)
{
    int fields[2][7] = {
        {a->year, a->month, a->day, a->hour, a->minute, a->second, a->hundredths},
        {b->year, b->month, b->day, b->hour, b->minute, b->second, b->hundredths}
    };

    for(int i = 0; i < 7; i++)
        if(fields[0][i] != fields[1][i]) return fields[0][i] < fields[1][i] ? -1 : 1;

    return 0;
}

/** Reads a number of up to @p digits digits; false when there is none. */
static bool number(const char **text, unsigned digits, unsigned *value, unsigned *read)
{
    *value = 0;
    *read  = 0;

    while(isdigit((unsigned char)**text) && *read < digits)
    {
        *value = *value * 10 + (unsigned)(**text - '0');
        (*text)++;
        (*read)++;
    }

    return *read > 0;
}

bool copy_parse_date(const char *text, copy_time *date)
{
    static const unsigned char days[12] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    unsigned                   month, day, year, read;

    if(!number(&text, 2, &month, &read)) return false;
    if(*text != '-' && *text != '/' && *text != '.') return false;

    char separator = *text++;

    if(!number(&text, 2, &day, &read)) return false;
    if(*text++ != separator) return false;
    if(!number(&text, 4, &year, &read) || *text) return false;
    if(read == 2)
        year += year >= 80 ? 1900 : 2000;
    else if(read != 4)
        return false;

    if(month < 1 || month > 12 || day < 1 || day > days[month - 1] || year < 1980 || year > 2107) return false;

    bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;

    if(month == 2 && day == 29 && !leap) return false;

    memset(date, 0, sizeof(*date));
    date->year  = (uint16_t)year;
    date->month = (uint8_t)month;
    date->day   = (uint8_t)day;

    return true;
}

bool copy_path_inside(const char *directory, const char *path)
{
    size_t length = strlen(directory);

    // A root such as C:\ ends with its backslash; everything on the drive is inside it.
    while(length && directory[length - 1] == '\\') length--;

    for(size_t i = 0; i < length; i++)
        if(fold(directory[i]) != fold(path[i])) return false;

    return path[length] == '\0' || path[length] == '\\';
}

bool copy_join(const char *directory, const char *name, char *out, size_t size)
{
    size_t length = strlen(directory);
    bool   bare   = !length || directory[length - 1] == '\\' || directory[length - 1] == ':';
    int    made   = snprintf(out, size, "%s%s%s", directory, bare ? "" : "\\", name);

    return made >= 0 && (size_t)made < size;
}

bool copy_absolute(const char *path, const char *cwd, char *out, size_t size)
{
    char   whole[1024];
    size_t used;

    if(size < 4) return false;

    // The drive, then where the path starts from.
    char drive = (char)fold(path[0] && path[1] == ':' ? path[0] : cwd[0]);

    if(path[0] && path[1] == ':') path += 2;

    if(path[0] == '\\' || path[0] == '/')
        used = (size_t)snprintf(whole, sizeof(whole), "%c:%s", drive, path);
    else
    {
        const char *below = cwd[0] && cwd[1] == ':' ? cwd + 2 : cwd;

        // Empty parts, such as the one a doubled backslash leaves, are skipped below.
        used = (size_t)snprintf(whole, sizeof(whole), "%c:\\%s\\%s", drive, below, path);
    }

    if(used >= sizeof(whole)) return false;

    // Each part after the root, with . dropped and .. taking the one before it away.
    size_t length = 3;

    out[0] = drive;
    out[1] = ':';
    out[2] = '\\';
    out[3] = '\0';

    for(char *part = whole + 3; *part;)
    {
        size_t n = strcspn(part, "\\/");

        if(n == 2 && part[0] == '.' && part[1] == '.')
        {
            if(length == 3) return false;

            while(length > 3 && out[length - 1] != '\\') length--;

            if(length > 3) length--;

            out[length] = '\0';
        }
        else if(n && !(n == 1 && part[0] == '.'))
        {
            if(length + (length > 3) + n + 1 > size) return false;
            if(length > 3) out[length++] = '\\';

            memcpy(out + length, part, n);
            length += n;
            out[length] = '\0';
        }

        part += n;

        if(*part) part++;
    }

    return true;
}

const char *copy_name_part(const char *path)
{
    const char *slash = strrchr(path, '\\');

    if(slash) return slash + 1;
    if(path[0] && path[1] == ':') return path + 2;

    return path;
}

bool copy_excluded(const char *const *strings, size_t count, const char *path)
{
    for(size_t i = 0; i < count; i++)
    {
        size_t length = strlen(strings[i]);

        if(!length) continue;

        for(const char *p = path; *p; p++)
        {
            size_t j = 0;

            while(j < length && p[j] && fold(p[j]) == fold(strings[i][j])) j++;

            if(j == length) return true;
        }
    }

    return false;
}

static const uint8_t restart_magic[8] = {'D', 'O', 'S', '6', '4', 'X', 'Z', 0x1A};

static void put(uint8_t *out, uint64_t value, unsigned bytes)
{
    for(unsigned i = 0; i < bytes; i++) out[i] = (uint8_t)(value >> (8 * i));
}

static uint64_t get(const uint8_t *in, unsigned bytes)
{
    uint64_t value = 0;

    for(unsigned i = 0; i < bytes; i++) value |= (uint64_t)in[i] << (8 * i);

    return value;
}

/** FNV-1a, so that a record torn by a power cut is not taken for a good one. */
static uint32_t checksum(const uint8_t *in, size_t size)
{
    uint32_t hash = 2166136261u;

    for(size_t i = 0; i < size; i++) hash = (hash ^ in[i]) * 16777619u;

    return hash;
}

size_t copy_restart_encode(const copy_restart *record, uint8_t *out, size_t size)
{
    const char *end    = memchr(record->source, '\0', COPY_RESTART_PATH);
    size_t      length = end ? (size_t)(end - record->source) : COPY_RESTART_PATH;

    if(length == COPY_RESTART_PATH || size < 44 + length) return 0;

    memcpy(out, restart_magic, sizeof(restart_magic));
    put(out + 8, 1, 4);
    put(out + 12, length, 4);
    put(out + 16, record->size, 8);
    put(out + 24, record->modified.year, 2);
    out[26] = record->modified.month;
    out[27] = record->modified.day;
    out[28] = record->modified.hour;
    out[29] = record->modified.minute;
    out[30] = record->modified.second;
    out[31] = record->modified.hundredths;
    put(out + 32, record->done, 8);
    memcpy(out + 40, record->source, length);
    put(out + 40 + length, checksum(out, 40 + length), 4);

    return 44 + length;
}

bool copy_restart_decode(const uint8_t *in, size_t size, copy_restart *record)
{
    if(size < 44 || memcmp(in, restart_magic, sizeof(restart_magic)) || get(in + 8, 4) != 1) return false;

    uint64_t length = get(in + 12, 4);

    if(length >= COPY_RESTART_PATH || size < 44 + length) return false;
    if(get(in + 40 + length, 4) != checksum(in, 40 + length)) return false;

    record->size                = get(in + 16, 8);
    record->modified.year       = (uint16_t)get(in + 24, 2);
    record->modified.month      = in[26];
    record->modified.day        = in[27];
    record->modified.hour       = in[28];
    record->modified.minute     = in[29];
    record->modified.second     = in[30];
    record->modified.hundredths = in[31];
    record->done                = get(in + 32, 8);
    memcpy(record->source, in + 40, length);
    record->source[length] = '\0';

    return true;
}

uint64_t copy_restart_resume(const copy_restart *saved, const copy_restart *now, uint64_t target_size)
{
    if(saved->size != now->size || copy_compare_times(&saved->modified, &now->modified)) return 0;
    if(strlen(saved->source) != strlen(now->source)) return 0;

    for(const char *a = saved->source, *b = now->source; *a; a++, b++)
        if(fold(*a) != fold(*b)) return 0;

    // A copy shorter than the record says lost what was written after it: its entry was not brought up to date.
    if(saved->done > saved->size || saved->done > target_size) return 0;

    return saved->done;
}

bool copy_restart_name(const char *target, char *out, size_t size)
{
    int length = snprintf(out, size, "%s.$XZ", target);

    return length >= 0 && (size_t)length < size;
}