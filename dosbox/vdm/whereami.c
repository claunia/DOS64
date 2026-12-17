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
 * @file whereami.c
 * @brief whereami's functions for the VDM, in place of the library's own, which does not know DOS64: the program's
 * path, from its Process Info Block.
 */

#include <dos64/dos64.h>
#include <string.h>
#include <whereami.h>

static int program_path(char *out, int capacity, int *dirname_length)
{
    const char *path   = dos64_get_pib()->program;
    int         length = (int)strlen(path);

    if(out && capacity >= length) memcpy(out, path, (size_t)length);

    if(dirname_length)
    {
        *dirname_length = 0;

        for(int i = 0; i < length; i++)
            if(path[i] == '\\' || path[i] == '/') *dirname_length = i;
    }

    return length;
}

int wai_getExecutablePath(char *out, int capacity, int *dirname_length)
{ return program_path(out, capacity, dirname_length); }

int wai_getModulePath(char *out, int capacity, int *dirname_length)
{ return program_path(out, capacity, dirname_length); }