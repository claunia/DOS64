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
 * @file dbcsfile.c
 * @brief Reading DBCS.SYS from a file, for programs that convert short names and labels themselves.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <nls/codepage.h>
#include <nls/dbcsfile.h>

#define DBCS_FILE_MAX (4L << 20)
#define DBCS_PAGES    4

/// The pairs registered, which must stay, and the files they point into.
static nls_dbcs pairs[DBCS_PAGES];
static unsigned registered;

/** Reads a whole file into memory, aligned for the pairs' tables; NULL when it cannot. */
static void *read_file(const char *path, size_t *size)
{
    FILE *file = fopen(path, "rb");
    void *data = NULL;
    long  length;

    if(!file) return NULL;

    if(fseek(file, 0, SEEK_END) == 0 && (length = ftell(file)) > 0 && length <= DBCS_FILE_MAX &&
       fseek(file, 0, SEEK_SET) == 0 && (data = malloc((size_t)length)) != NULL)
    {
        if(fread(data, 1, (size_t)length, file) == (size_t)length)
            *size = (size_t)length;
        else
        {
            free(data);
            data = NULL;
        }
    }

    fclose(file);

    return data;
}

bool nls_dbcs_load(const char *path, uint16_t codepage)
{
    if(!nls_codepage_is_dbcs(nls_codepage_find(codepage))) return false;

    if(nls_dbcs_registered(codepage)) return true;

    if(registered == DBCS_PAGES) return false;

    size_t size = 0;
    void  *file = read_file(path, &size);

    if(!file) return false;

    if(!nls_dbcs_find(file, size, codepage, &pairs[registered]))
    {
        free(file);
        return false;
    }

    nls_dbcs_register(codepage, &pairs[registered++]);

    return true;
}

bool nls_dbcs_load_beside(const char *program, uint16_t codepage)
{
    const char *separator = NULL;
    char        path[512];

    for(const char *c = program ? program : ""; *c; c++)
        if(*c == '\\' || *c == '/' || *c == ':') separator = c;

    if(!separator || (size_t)(separator - program) + sizeof("DBCS.SYS") > sizeof(path))
        snprintf(path, sizeof(path), "DBCS.SYS");
    else
        snprintf(path, sizeof(path), "%.*sDBCS.SYS", (int)(separator - program + 1), program);

    return nls_dbcs_load(path, codepage);
}