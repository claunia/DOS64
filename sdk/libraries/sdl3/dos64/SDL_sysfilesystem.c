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
 * @file SDL_sysfilesystem.c
 * @brief SDL's directories of a program's files on DOS64.
 *
 * DOS64 has no directory per user: a program keeps its settings beside itself, so SDL_GetPrefPath() is a directory
 * for the organization and the application under the program's own, and there are no user folders.
 */

#include "SDL_internal.h"

#ifdef SDL_FILESYSTEM_DOS64

#include <dos64.h>

#include "filesystem/SDL_sysfilesystem.h"

/* The length of the program's directory, its backslash included; 0 when the path has none. */
static size_t directory_length(const char *program)
{
    const char *end = SDL_strrchr(program, '\\');

    return end ? (size_t)(end - program) + 1 : 0;
}

char *SDL_SYS_GetBasePath(void)
{
    const char  *program = dos64_get_pib()->program;
    const size_t length  = directory_length(program);

    if (!length) {
        SDL_SetError("The program's path is not known");
        return NULL;
    }

    return SDL_strndup(program, length);
}

char *SDL_SYS_GetExeName(void)
{
    const char *program = dos64_get_pib()->program;

    return SDL_strdup(program + directory_length(program));
}

/* Adds the directory @p name to @p path, which ends in a backslash, making it when it is not there. */
static bool enter(char *path, size_t size, const char *name)
{
    int64_t attributes;

    SDL_strlcat(path, name, size);
    attributes = dos64_get_attributes(path);

    if (attributes < 0 && dos64_mkdir(path) < 0) {
        return SDL_SetError("Couldn't make the directory %s", path);
    }

    if (attributes >= 0 && !(attributes & DOS64_ATTR_DIRECTORY)) {
        return SDL_SetError("%s is not a directory", path);
    }

    SDL_strlcat(path, "\\", size);
    return true;
}

char *SDL_SYS_GetPrefPath(const char *org, const char *app)
{
    char  *base, *path;
    size_t size;

    if (!app) {
        SDL_InvalidParamError("app");
        return NULL;
    }

    if (!org) {
        org = "";
    }

    base = SDL_SYS_GetBasePath();

    if (!base) {
        return NULL;
    }

    size = SDL_strlen(base) + SDL_strlen(org) + SDL_strlen(app) + 3;
    path = (char *)SDL_malloc(size);

    if (path) {
        SDL_strlcpy(path, base, size);

        if ((*org && !enter(path, size, org)) || (*app && !enter(path, size, app))) {
            SDL_free(path);
            path = NULL;
        }
    }

    SDL_free(base);
    return path;
}

char *SDL_SYS_GetUserFolder(SDL_Folder folder)
{
    (void)folder;
    SDL_SetError("DOS64 has no user folders");
    return NULL;
}

#endif