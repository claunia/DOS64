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
 * @file filesys.c
 * @brief The file systems' drivers in CONFIG.SYS (D392): when DOS64 is upgraded from a version whose kernel read FAT,
 * exFAT and CDs itself to one that reads them through FAT.IFS, EXFAT.IFS and CDFS.IFS, PKG adds the IFS= lines that
 * load them, and UDF.IFS's, which DOS64 needs to read those volumes, at the start of CONFIG.SYS, the drive's own file
 * system's first and UDF.IFS before CDFS.IFS, so that it takes the discs both read.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#include "pkg.h"

/** Whether @p text names the driver @p file, "FAT.IFS", not as the end of another's name, "EXFAT.IFS". */
static bool names_driver(const char *text, size_t length, const char *file)
{
    size_t n = strlen(file);

    for(size_t i = 0; i + n <= length; i++)
    {
        size_t j = 0;

        while(j < n && toupper((unsigned char)text[i + j]) == toupper((unsigned char)file[j])) j++;

        if(j == n && (i == 0 || !isalnum((unsigned char)text[i - 1]))) return true;
    }

    return false;
}

int pkg_file_systems(const pkg_state *s)
{
    char             path[16];
    dos64_drive_info drive;

    snprintf(path, sizeof(path), "%c:\\CONFIG.SYS", s->drive);

    bool exfat = dos64_get_drive_info(s->drive - 'A' + 1, &drive) >= 0 && !dos64_stricmp(drive.filesystem, "exFAT");

    // UDF.IFS before CDFS.IFS, so that it takes the discs both read.
    const char *names[] = {exfat ? "EXFAT" : "FAT", exfat ? "FAT" : "EXFAT", "UDF", "CDFS"};

    // The file as it is, lines and ends kept.
    FILE  *in   = fopen(path, "rb");
    char  *text = NULL;
    size_t size = 0;

    if(in)
    {
        fseek(in, 0, SEEK_END);

        long length = ftell(in);

        fseek(in, 0, SEEK_SET);
        text = malloc(length > 0 ? (size_t)length + 1 : 1);

        if(!text || fread(text, 1, (size_t)length, in) != (size_t)length)
        {
            fclose(in);
            free(text);
            return -1;
        }

        size = (size_t)length;
        fclose(in);
    }

    char  *out  = malloc(size + 128);
    size_t used = 0;

    if(!out)
    {
        free(text);
        return -1;
    }

    for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
    {
        char file[16];

        snprintf(file, sizeof(file), "%s.IFS", names[i]);

        if(text && names_driver(text, size, file)) continue;

        used += (size_t)sprintf(out + used, "IFS=%c:\\DOS64\\%s\r\n", s->drive, file);
    }

    if(!used)
    {
        free(text);
        free(out);
        return 0;
    }

    if(text) memcpy(out + used, text, size);

    used += size;
    free(text);

    FILE *written = fopen(path, "wb");
    bool  ok      = written && fwrite(out, 1, used, written) == used;

    if(written && fclose(written) != 0) ok = false;

    free(out);
    return ok ? 1 : -1;
}