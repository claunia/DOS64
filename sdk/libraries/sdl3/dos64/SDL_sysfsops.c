// SPDX-License-Identifier: Zlib
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
 *
 * This software is provided 'as-is', without any express or implied warranty. In no event will the authors be held
 * liable for any damages arising from the use of this software.
 *
 * Permission is granted to anyone to use this software for any purpose, including commercial applications, and to
 * alter it and redistribute it freely, subject to the following restrictions:
 *
 * 1. The origin of this software must not be misrepresented; you must not claim that you wrote the original software.
 *    If you use this software in a product, an acknowledgment in the product documentation would be appreciated but is
 *    not required.
 * 2. Altered source versions must be plainly marked as such, and must not be misrepresented as being the original
 *    software.
 * 3. This notice may not be removed or altered from any source distribution.
 */
/**
 * @file SDL_sysfsops.c
 * @brief SDL's files and directories on DOS64.
 */

#include "SDL_internal.h"

#ifdef SDL_FSOPS_DOS64

#include <dos64.h>

#include "filesystem/SDL_sysfilesystem.h"
#include "time/SDL_time_c.h"

/* Every file and directory, whatever its attributes. */
#define EVERY_ENTRY (DOS64_ATTR_DIRECTORY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM)

static bool separator(char c)
{
    return c == '\\' || c == '/';
}

bool SDL_SYS_EnumerateDirectory(const char *path, SDL_EnumerateDirectoryCallback cb, void *userdata)
{
    SDL_EnumerationResult result    = SDL_ENUM_CONTINUE;
    char                 *directory = NULL, *pattern = NULL;
    dos64_find_data      *data;
    size_t                length = SDL_strlen(path);
    int64_t               search;

    // The callback is given the directory with one separator at its end.
    while (length > 0 && separator(path[length - 1])) {
        length--;
    }

    if (SDL_asprintf(&directory, "%.*s%s", (int)length, path, *path ? "\\" : "") < 0) {
        return false;
    }

    if (SDL_asprintf(&pattern, "%s*", directory) < 0) {
        SDL_free(directory);
        return false;
    }

    data = (dos64_find_data *)SDL_malloc(sizeof(*data));

    if (!data) {
        SDL_free(pattern);
        SDL_free(directory);
        return false;
    }

    search = dos64_find_first(pattern, EVERY_ENTRY, data);
    SDL_free(pattern);

    if (search < 0) {
        // An empty root directory has no entry at all, not even "." and "..".
        const int64_t attributes = dos64_get_attributes(*path ? path : ".");

        SDL_free(data);
        SDL_free(directory);

        if (search == -DOS64_E_NO_MORE_FILES || search == -DOS64_E_FILE_NOT_FOUND) {
            if (attributes >= 0 && (attributes & DOS64_ATTR_DIRECTORY)) {
                return true;
            }
        }

        return SDL_SetError("Can't open directory: %s", path);
    }

    do {
        if (SDL_strcmp(data->name, ".") != 0 && SDL_strcmp(data->name, "..") != 0) {
            result = cb(userdata, directory, data->name);
        }
    } while (result == SDL_ENUM_CONTINUE && dos64_find_next(search, data) >= 0);

    dos64_find_close(search);
    SDL_free(data);
    SDL_free(directory);
    return result != SDL_ENUM_FAILURE;
}

bool SDL_SYS_RemovePath(const char *path)
{
    const int64_t attributes = dos64_get_attributes(path);
    int64_t       result;

    // It's already gone: this is a success.
    if (attributes == -DOS64_E_FILE_NOT_FOUND || attributes == -DOS64_E_PATH_NOT_FOUND) {
        return true;
    }

    result = (attributes >= 0 && (attributes & DOS64_ATTR_DIRECTORY)) ? dos64_rmdir(path) : dos64_delete(path);
    return result >= 0 ? true : SDL_SetError("Can't remove path %s: DOS64 error %d", path, (int)-result);
}

bool SDL_SYS_RenamePath(const char *oldpath, const char *newpath)
{
    int64_t result = dos64_rename(oldpath, newpath);

    // SDL replaces a file that has the new name, which DOS64 does not: it goes first. The new name may also be the old
    // one in other letters, and a directory is never replaced.
    if (result < 0) {
        const int64_t old_attributes = dos64_get_attributes(oldpath);
        const int64_t new_attributes = dos64_get_attributes(newpath);

        if (old_attributes >= 0 && new_attributes >= 0 && !(old_attributes & DOS64_ATTR_DIRECTORY) &&
            !(new_attributes & DOS64_ATTR_DIRECTORY) && dos64_delete(newpath) >= 0) {
            result = dos64_rename(oldpath, newpath);
        }
    }

    return result >= 0 ? true : SDL_SetError("Can't rename path %s: DOS64 error %d", oldpath, (int)-result);
}

bool SDL_SYS_CopyFile(const char *oldpath, const char *newpath)
{
    SDL_IOStream *input, *output = NULL;
    char          buffer[4096];
    size_t        length;
    bool          result = false;

    input = SDL_IOFromFile(oldpath, "rb");

    if (input) {
        output = SDL_IOFromFile(newpath, "wb");
    }

    if (output) {
        result = true;

        while (result && (length = SDL_ReadIO(input, buffer, sizeof(buffer))) > 0) {
            result = SDL_WriteIO(output, buffer, length) == length;
        }

        result = result && SDL_GetIOStatus(input) == SDL_IO_STATUS_EOF && SDL_FlushIO(output);
        result = SDL_CloseIO(output) && result;
    }

    if (input) {
        SDL_CloseIO(input);
    }

    return result;
}

bool SDL_SYS_CreateDirectory(const char *path)
{
    const int64_t result = dos64_mkdir(path);

    if (result >= 0) {
        return true;
    }

    // A directory that is there already is a success.
    const int64_t attributes = dos64_get_attributes(path);

    if (attributes >= 0 && (attributes & DOS64_ATTR_DIRECTORY)) {
        return true;
    }

    return SDL_SetError("Can't create directory %s: DOS64 error %d", path, (int)-result);
}

/* A file's time, which is local, as SDL's: 0 when it is unknown. */
static SDL_Time file_time(const dos64_time *time)
{
    dos64_zone_time zone;

    if (!time->year) {
        return 0;
    }

    SDL_zero(zone);
    zone.local = SDL_CivilToDays(time->year, time->month, time->day, NULL, NULL) * SDL_SECONDS_PER_DAY +
                 time->hour * 3600 + time->minute * 60 + time->second;

    if (dos64_convert_time(&zone, DOS64_CONVERT_FROM_LOCAL) < 0) {
        return 0;
    }

    return SDL_SECONDS_TO_NS(zone.utc) + SDL_MS_TO_NS(time->hundredths * 10);
}

bool SDL_SYS_GetPathInfo(const char *path, SDL_PathInfo *info)
{
    dos64_file_info file;
    int64_t         result;

    SDL_zero(file);
    result = dos64_get_info(path, &file);

    if (result < 0) {
        // A root directory has attributes and no more.
        const int64_t attributes = dos64_get_attributes(path);

        if (attributes < 0 || !(attributes & DOS64_ATTR_DIRECTORY)) {
            return SDL_SetError("Can't stat %s: DOS64 error %d", path, (int)-result);
        }

        SDL_zero(file);
        file.attributes = (uint8_t)attributes;
    }

    info->type        = (file.attributes & DOS64_ATTR_DIRECTORY) ? SDL_PATHTYPE_DIRECTORY : SDL_PATHTYPE_FILE;
    info->size        = info->type == SDL_PATHTYPE_FILE ? file.size : 0;
    info->create_time = file_time(&file.created);
    info->modify_time = file_time(&file.modified);
    info->access_time = file_time(&file.accessed);
    return true;
}

char *SDL_SYS_GetCurrentDirectory(void)
{
    char   buffer[1024];
    size_t length;

    if (dos64_getcwd(0, buffer, sizeof(buffer) - 1) < 0) {
        SDL_SetError("Can't get the current directory");
        return NULL;
    }

    length = SDL_strlen(buffer);

    if (length && buffer[length - 1] != '\\') {
        buffer[length]     = '\\';
        buffer[length + 1] = '\0';
    }

    return SDL_strdup(buffer);
}

#endif