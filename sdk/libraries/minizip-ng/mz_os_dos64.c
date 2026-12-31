// SPDX-License-Identifier: Zlib
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the terms of minizip-ng's own license, zlib's, as the library it is a part of: see its LICENSE.
 */
/**
 * @file mz_os_dos64.c
 * @brief minizip-ng's system functions on DOS64, as mz_os_posix.c and mz_os_win32.c are on theirs.
 *
 * Paths are UTF-8, as DOS64's are, with '\\' or '/' between directories. Attributes are DOS's, which ZIP files keep as
 * they are, and times are local, with the file's creation among them. DOS64 has no symbolic links. Of the encodings of
 * names from before ZIP files had UTF-8, code page 437, the format's own, is converted.
 */

#include "mz.h"
#include "mz_os.h"
#include "mz_strm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <dos64.h>

/** A directory being listed; dos64_find_first() gives its first entry when it opens. */
struct DIR
{
    int64_t         search;
    int             first;  ///< The first entry is in @c data, not read yet.
    dos64_find_data data;
    struct dirent   entry;
};

/** Code page 437's characters from 0x80. */
static const uint16_t cp437[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7, 0x00EA, 0x00EB, 0x00E8, 0x00EF,
    0x00EE, 0x00EC, 0x00C4, 0x00C5, 0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9,
    0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192, 0x00E1, 0x00ED, 0x00F3, 0x00FA,
    0x00F1, 0x00D1, 0x00AA, 0x00BA, 0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556, 0x2555, 0x2563, 0x2551, 0x2557,
    0x255D, 0x255C, 0x255B, 0x2510, 0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F,
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567, 0x2568, 0x2564, 0x2565, 0x2559,
    0x2558, 0x2552, 0x2553, 0x256B, 0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4, 0x03A6, 0x0398, 0x03A9, 0x03B4,
    0x221E, 0x03C6, 0x03B5, 0x2229, 0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248,
    0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0};

char *mz_os_utf8_string_create(const char *string, int32_t encoding)
{
    if(!string) return NULL;

    if(encoding == MZ_ENCODING_UTF8) return strdup(string);

    // Without the name converted, minizip-ng uses it as it is.
    if(encoding != MZ_ENCODING_CODEPAGE_437) return NULL;

    char *utf8 = malloc(strlen(string) * 3 + 1);
    char *to   = utf8;

    if(!utf8) return NULL;

    for(const unsigned char *c = (const unsigned char *)string; *c; c++)
    {
        unsigned character = *c < 0x80 ? *c : cp437[*c - 0x80];

        if(character < 0x80)
            *to++ = (char)character;
        else if(character < 0x800)
        {
            *to++ = (char)(0xC0 | character >> 6);
            *to++ = (char)(0x80 | (character & 0x3F));
        }
        else
        {
            *to++ = (char)(0xE0 | character >> 12);
            *to++ = (char)(0x80 | (character >> 6 & 0x3F));
            *to++ = (char)(0x80 | (character & 0x3F));
        }
    }

    *to = 0;
    return utf8;
}

void mz_os_utf8_string_delete(char **string)
{
    if(!string) return;

    free(*string);
    *string = NULL;
}

/** From RANDOM$, DOS64's device of random bytes, as others' is from getrandom(). */
int32_t mz_os_rand(uint8_t *buf, int32_t size)
{
    int64_t device = dos64_open("RANDOM$", DOS64_OPEN_READ, 0);
    int32_t done   = 0;

    if(device < 0) return MZ_INTERNAL_ERROR;

    while(done < size)
    {
        int64_t got = dos64_read(device, buf + done, (size_t)(size - done));

        if(got <= 0) break;

        done += (int32_t)got;
    }

    dos64_close(device);
    return done == size ? size : MZ_INTERNAL_ERROR;
}

int32_t mz_os_rename(const char *source_path, const char *target_path)
{
    return dos64_rename(source_path, target_path) < 0 ? MZ_EXIST_ERROR : MZ_OK;
}

int32_t mz_os_unlink(const char *path)
{
    // One file, never those a wildcard matches.
    if(!path || strpbrk(path, "*?")) return MZ_PARAM_ERROR;

    int64_t result = mz_os_is_dir(path) == MZ_OK ? dos64_rmdir(path) : dos64_delete(path);

    return result < 0 ? MZ_EXIST_ERROR : MZ_OK;
}

/** The details of @p path, which may end with a separator, as entries' directories do; whether it is there. */
static int get_info(const char *path, dos64_file_info *info)
{
    size_t length = path ? strlen(path) : 0;

    if(length < 2 || !mz_os_is_dir_separator(path[length - 1]) || path[length - 2] == ':')
        return length && dos64_get_info(path, info) >= 0;

    char *name = strdup(path);

    if(!name) return 0;

    mz_path_remove_slash(name);

    int found = *name && dos64_get_info(name, info) >= 0;

    free(name);
    return found;
}

int32_t mz_os_file_exists(const char *path)
{
    dos64_file_info info;

    return get_info(path, &info) ? MZ_OK : MZ_EXIST_ERROR;
}

int64_t mz_os_get_file_size(const char *path)
{
    dos64_file_info info;

    if(!get_info(path, &info) || info.attributes & DOS64_ATTR_DIRECTORY) return 0;

    return (int64_t)info.size;
}

int32_t mz_os_path_same_fs(const char *path_a, const char *path_b)
{
    dos64_file_info a, b;

    if(!path_a || !path_b) return MZ_PARAM_ERROR;

    return get_info(path_a, &a) && get_info(path_b, &b) && a.drive == b.drive ? MZ_OK : MZ_EXIST_ERROR;
}

/** A file's local time as a time_t; 0 when the file system does not keep it. */
static time_t to_time(const dos64_time *time)
{
    if(!time->year) return 0;

    struct tm tm = {.tm_year  = time->year - 1900,
                    .tm_mon   = time->month - 1,
                    .tm_mday  = time->day,
                    .tm_hour  = time->hour,
                    .tm_min   = time->minute,
                    .tm_sec   = time->second,
                    .tm_isdst = -1};
    time_t    result = mktime(&tm);

    return result == (time_t)-1 ? 0 : result;
}

/** Puts @p from in @p to; returns @p to, or NULL, which leaves a file's time alone, when there is none. */
static const dos64_time *from_time(time_t from, dos64_time *to)
{
    struct tm tm;

    if(!from || !localtime_r(&from, &tm) || tm.tm_year < 0) return NULL;

    *to = (dos64_time){.year   = (uint16_t)(tm.tm_year + 1900),
                       .month  = (uint8_t)(tm.tm_mon + 1),
                       .day    = (uint8_t)tm.tm_mday,
                       .hour   = (uint8_t)tm.tm_hour,
                       .minute = (uint8_t)tm.tm_min,
                       .second = (uint8_t)tm.tm_sec};
    return to;
}

int32_t mz_os_get_file_date(const char *path, time_t *modified_date, time_t *accessed_date, time_t *creation_date)
{
    dos64_file_info info;

    if(!get_info(path, &info)) return MZ_INTERNAL_ERROR;

    if(modified_date) *modified_date = to_time(&info.modified);
    if(accessed_date) *accessed_date = to_time(&info.accessed);
    if(creation_date) *creation_date = to_time(&info.created);

    return MZ_OK;
}

int32_t mz_os_set_file_date(const char *path, time_t modified_date, time_t accessed_date, time_t creation_date)
{
    dos64_time modified, accessed, created;

    return dos64_set_times(path, from_time(creation_date, &created), from_time(modified_date, &modified),
                           from_time(accessed_date, &accessed)) < 0
               ? MZ_INTERNAL_ERROR
               : MZ_OK;
}

int32_t mz_os_get_file_attribs(const char *path, uint32_t *attributes)
{
    dos64_file_info info;

    *attributes = 0;

    if(!get_info(path, &info)) return MZ_INTERNAL_ERROR;

    *attributes = info.attributes;
    return MZ_OK;
}

int32_t mz_os_set_file_attribs(const char *path, uint32_t attributes)
{
    attributes &= DOS64_ATTR_READ_ONLY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_ARCHIVE;

    return dos64_set_attributes(path, attributes) < 0 ? MZ_INTERNAL_ERROR : MZ_OK;
}

int32_t mz_os_make_dir(const char *path)
{
    // mz_dir_make() makes each directory of a path in turn, and the first is a drive in "C:\DIR".
    if(path[0] && path[1] == ':' && !path[2]) return MZ_OK;

    return dos64_mkdir(path) >= 0 || mz_os_is_dir(path) == MZ_OK ? MZ_OK : MZ_INTERNAL_ERROR;
}

DIR *mz_os_open_dir(const char *path)
{
    if(!path) return NULL;

    size_t length  = strlen(path);
    char  *pattern = malloc(length + 5);
    DIR   *dir     = calloc(1, sizeof(DIR));

    if(pattern && dir)
    {
        int separated = !length || mz_os_is_dir_separator(path[length - 1]) || path[length - 1] == ':';

        snprintf(pattern, length + 5, "%s%s*.*", path, separated ? "" : "\\");
        dir->search =
            dos64_find_first(pattern, DOS64_ATTR_DIRECTORY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM, &dir->data);
        dir->first = dir->search >= 0;
    }

    free(pattern);

    // A root directory with nothing in it is open, and has no entries.
    if(!pattern || !dir || (dir->search < 0 && mz_os_is_dir(path) != MZ_OK))
    {
        free(dir);
        return NULL;
    }

    return dir;
}

struct dirent *mz_os_read_dir(DIR *dir)
{
    if(!dir || dir->search < 0) return NULL;

    if(!dir->first && dos64_find_next(dir->search, &dir->data) < 0) return NULL;

    _Static_assert(sizeof(dir->entry.d_name) >= sizeof(dir->data.name), "every name fits");

    dir->first = 0;
    strcpy(dir->entry.d_name, dir->data.name);
    return &dir->entry;
}

int32_t mz_os_close_dir(DIR *dir)
{
    if(!dir) return MZ_PARAM_ERROR;

    if(dir->search >= 0) dos64_find_close(dir->search);

    free(dir);
    return MZ_OK;
}

int32_t mz_os_is_dir_separator(char c) { return c == '\\' || c == '/'; }

int32_t mz_os_is_dir(const char *path)
{
    dos64_file_info info;

    return get_info(path, &info) && info.attributes & DOS64_ATTR_DIRECTORY ? MZ_OK : MZ_EXIST_ERROR;
}

int32_t mz_os_is_symlink(const char *path)
{
    MZ_UNUSED(path);
    return MZ_EXIST_ERROR;
}

int32_t mz_os_get_link_attribs(const char *path, uint32_t *attributes)
{
    return mz_os_get_file_attribs(path, attributes);
}

int32_t mz_os_make_symlink(const char *path, const char *target_path)
{
    MZ_UNUSED(path);
    MZ_UNUSED(target_path);
    return MZ_SUPPORT_ERROR;
}

int32_t mz_os_read_symlink(const char *path, char *target_path, int32_t max_target_path)
{
    MZ_UNUSED(path);
    MZ_UNUSED(target_path);
    MZ_UNUSED(max_target_path);
    return MZ_SUPPORT_ERROR;
}

int32_t mz_os_get_temp_path(char *path, int32_t max_path, const char *prefix)
{
    if(!path || max_path <= 0) return MZ_PARAM_ERROR;

    const char *directory = getenv("TEMP");

    if(!directory || !*directory) directory = getenv("TMP");
    if(!directory || !*directory) directory = ".";

    size_t length    = strlen(directory);
    int    separated = mz_os_is_dir_separator(directory[length - 1]) || directory[length - 1] == ':';

    // The file is made, so that no other program is given its name.
    for(int tries = 0; tries < 100; tries++)
    {
        uint32_t number;

        mz_os_rand((uint8_t *)&number, sizeof(number));

        int needed = snprintf(path, (size_t)max_path, "%s%s%s%08X.TMP", directory, separated ? "" : "\\",
                              prefix ? prefix : "", (unsigned)number);

        if(needed < 0 || needed >= max_path) return MZ_BUF_ERROR;

        int64_t handle = dos64_open(path, DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_EXCLUSIVE, 0);

        if(handle >= 0)
        {
            dos64_close(handle);
            return MZ_OK;
        }

        if(handle != -DOS64_E_FILE_EXISTS) break;
    }

    return MZ_INTERNAL_ERROR;
}

uint64_t mz_os_ms_time(void) { return (uint64_t)dos64_ticks(); }