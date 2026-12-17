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
 * @file file.c
 * @brief VDM.INI on disk: where it is, and changing it.
 */

#include "vdmini/vdmini.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** The longest VDM.INI changed: the one DOS64 comes with is a few KB. */
#define VDMINI_MAX (256 * 1024)

void vdmini_path(const char *program, const char *comspec, char *path, size_t size)
{
    const char *slash = program ? strrchr(program, '\\') : NULL;

    if(slash)
    {
        snprintf(path, size, "%.*s\\VDM\\VDM.INI", (int)(slash - program), program);
        return;
    }

    const char drive = comspec && isalpha((unsigned char)comspec[0]) && comspec[1] == ':' ? comspec[0] : 'C';

    snprintf(path, size, "%c:\\DOS64\\VDM\\VDM.INI", toupper((unsigned char)drive));
}

vdmini_file vdmini_update(const char *path, const vdmini_changes *changes, vdmini_state *state)
{
    // Room for the file and the lines the changes add.
    const size_t size   = VDMINI_MAX + 1024;
    char        *buffer = malloc(size * 3);

    if(!buffer) return VDMINI_FILE_UNREADABLE;

    char  *text = buffer, *out = buffer + size, *scratch = buffer + size * 2;
    size_t length = 0;
    FILE  *file   = fopen(path, "rb");

    if(file)
    {
        length    = fread(text, 1, VDMINI_MAX + 1, file);
        bool fine = !ferror(file) && length <= VDMINI_MAX;

        fclose(file);

        if(!fine)
        {
            free(buffer);
            return VDMINI_FILE_UNREADABLE;
        }
    }

    size_t      written = vdmini_apply(text, length, changes, out, scratch, size);
    vdmini_file result  = VDMINI_FILE_OK;

    if(!written && (changes->xms != VDMINI_SAME || changes->umb != VDMINI_SAME || changes->ems != VDMINI_SAME ||
                    changes->vcpi != VDMINI_SAME || changes->dpmi_host != VDMINI_SAME))
        result = VDMINI_FILE_UNREADABLE;
    else if(written != length || memcmp(out, text, length) != 0)
    {
        file = fopen(path, "wb");

        if(!file || fwrite(out, 1, written, file) != written) result = VDMINI_FILE_UNWRITABLE;

        if(file && fclose(file) != 0) result = VDMINI_FILE_UNWRITABLE;

        if(result == VDMINI_FILE_OK)
        {
            text   = out;
            length = written;
        }
    }

    vdmini_read(text, length, state);
    free(buffer);
    return result;
}