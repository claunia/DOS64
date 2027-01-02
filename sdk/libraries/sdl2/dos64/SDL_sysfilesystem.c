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
 * for the organization and the application under the program's own.
 */

#include "SDL_internal.h"

#ifdef SDL_FILESYSTEM_DOS64

#include <dos64.h>

#include "SDL_error.h"
#include "SDL_filesystem.h"

char *SDL_GetBasePath(void)
{
    const char *program = dos64_get_pib()->program;
    const char *end     = SDL_strrchr(program, '\\');
    size_t      length;
    char       *path;

    if (!end) {
        SDL_SetError("The program's path is not known");
        return NULL;
    }

    length = (size_t)(end - program) + 1;
    path   = (char *)SDL_malloc(length + 1);

    if (!path) {
        SDL_OutOfMemory();
        return NULL;
    }

    SDL_memcpy(path, program, length);
    path[length] = '\0';
    return path;
}

/* Adds the directory @p name to @p path, which ends in a backslash, making it when it is not there. */
static int enter(char *path, size_t size, const char *name)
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
    return 0;
}

char *SDL_GetPrefPath(const char *org, const char *app)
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

    base = SDL_GetBasePath();

    if (!base) {
        return NULL;
    }

    size = SDL_strlen(base) + SDL_strlen(org) + SDL_strlen(app) + 3;
    path = (char *)SDL_malloc(size);

    if (!path) {
        SDL_free(base);
        SDL_OutOfMemory();
        return NULL;
    }

    SDL_strlcpy(path, base, size);
    SDL_free(base);

    if ((*org && enter(path, size, org) != 0) || (*app && enter(path, size, app) != 0)) {
        SDL_free(path);
        return NULL;
    }

    return path;
}

#endif