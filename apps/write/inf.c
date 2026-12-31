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
 * The file is a header line and the name's key:
 *
 *     SAPPHIRE WRITE INF 1
 *     Name=Natalia Portillo
 *
 * The header decides whether the file is ours; the name is read when present and defaults to
 * empty, and unknown keys are ignored, so a hand-edited file degrades instead of breaking. The
 * name is truncated to WT_INF_NAME_MAX and kept on one line.
 */

#include "inf.h"

#include <stdio.h>
#include <string.h>

#define WT_INF_HEADER "SAPPHIRE WRITE INF 1"

int wt_inf_load(const char *path, wt_inf *inf)
{
    char  line[160];
    FILE *f;

    inf->name[0] = 0;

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

        if(strcmp(line, "Name") == 0) snprintf(inf->name, sizeof(inf->name), "%s", value);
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

    ok = fprintf(f, "%s\nName=%s\n", WT_INF_HEADER, name) >= 0;

    if(fclose(f) != 0) ok = 0;

    return ok;
}