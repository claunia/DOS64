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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file inf.c
 * @brief WRITE.APP's personalization file WRITE.INF, our own text format (D518).
 *
 * The file is three key=value lines under a header line:
 *
 *     SAPPHIRE WRITE INF 1
 *     Name=Natalia Portillo
 *     Floppy=2
 *     HardDisk=1
 *
 * The header decides whether the file is ours; the keys are read when present and default
 * otherwise (no name, one floppy, hard disk), and unknown keys are ignored, so a hand-edited file
 * degrades instead of breaking. The name is truncated to WT_INF_NAME_MAX and the drives clamped
 * to their ranges.
 */

#include "inf.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WT_INF_HEADER "SAPPHIRE WRITE INF 1"

/* Sets the drives' defaults and clears the name. */
static void wt_inf_defaults(wt_inf *inf)
{
    memset(inf, 0, sizeof(*inf));
    inf->floppy    = 1;
    inf->hard_disk = 1;
}

/* Reads one line's value as an int, clamped to lo..hi; the default when it is not a number. */
static int wt_inf_int(const char *value, int lo, int hi, int fallback)
{
    char *end;
    long  v = strtol(value, &end, 10);

    if(end == value || *end) return fallback;
    if(v < lo) v = lo;
    if(v > hi) v = hi;

    return (int)v;
}

int wt_inf_load(const char *path, wt_inf *inf)
{
    char  line[160];
    FILE *f;

    wt_inf_defaults(inf);

    f = fopen(path, "rb");
    if(!f) return 0;

    /* The header line decides whether the file is ours. */
    if(!fgets(line, sizeof(line), f) || strncmp(line, WT_INF_HEADER, strlen(WT_INF_HEADER)) != 0)
    {
        fclose(f);
        return 0;
    }

    while(fgets(line, sizeof(line), f))
    {
        char *eq = strchr(line, '=');
        char *value;

        if(!eq) continue;

        *eq   = 0;
        value = eq + 1;

        /* The line's ending comes off the value. */
        value[strcspn(value, "\r\n")] = 0;

        if(strcmp(line, "Name") == 0)
        {
            snprintf(inf->name, sizeof(inf->name), "%s", value);
        }
        else if(strcmp(line, "Floppy") == 0)
        {
            inf->floppy = wt_inf_int(value, 0, 2, inf->floppy);
        }
        else if(strcmp(line, "HardDisk") == 0)
        {
            inf->hard_disk = wt_inf_int(value, 0, 1, inf->hard_disk);
        }
    }

    fclose(f);
    return 1;
}

int wt_inf_save(const char *path, const wt_inf *inf)
{
    char  name[WT_INF_NAME_MAX + 1];
    FILE *f;
    int   ok;

    /* The name is one line's value, so no line endings survive into the file. */
    snprintf(name, sizeof(name), "%s", inf->name);
    name[strcspn(name, "\r\n")] = 0;

    f = fopen(path, "wb");
    if(!f) return 0;

    ok = fprintf(f, "%s\nName=%s\nFloppy=%d\nHardDisk=%d\n", WT_INF_HEADER, name, inf->floppy,
                 inf->hard_disk) >= 0;

    if(fclose(f) != 0) ok = 0;

    return ok;
}