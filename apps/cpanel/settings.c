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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file settings.c
 * @brief CPANEL's file formats, starting with SAPPHIRE.INI's Scale key (D409).
 *
 * SAPPHIRE.EXE recognizes only Scale= and scale= after leading whitespace, and reads them in 512-byte fgets()
 * chunks. The reader and writer here use that same recognizer; the writer removes every recognized key, including
 * empty and duplicate ones, and copies every other byte before appending one canonical key.
 */

#include "settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** Whether a reader chunk starts a Scale key. Returns its value and length after the same trimming SAPPHIRE uses. */
static bool scale_key(const char *line, const char **value, size_t *value_len)
{
    const char *p = line;

    while(*p == ' ' || *p == '\t') p++;

    const char *end = p + strlen(p);

    while(end > p && (end[-1] == '\r' || end[-1] == '\n' || end[-1] == ' ' || end[-1] == '\t')) end--;

    if(end == p || *p == ';' || *p == '#') return false;

    if((size_t)(end - p) < 6 || (strncmp(p, "Scale=", 6) != 0 && strncmp(p, "scale=", 6) != 0)) return false;

    const char *v = p + 6;

    while(v < end && (*v == ' ' || *v == '\t')) v++;

    *value     = v;
    *value_len = (size_t)(end - v);
    return true;
}

int cp_settings_scale_read(const char *path)
{
    int   scale = 0;
    FILE *f     = fopen(path, "rb");

    if(!f) return 0;

    char line[512];

    while(fgets(line, sizeof(line), f))
    {
        const char *value;
        size_t      length;

        if(!scale_key(line, &value, &length) || length == 0) continue;

        char text[512];

        memcpy(text, value, length);
        text[length] = 0;
        scale        = atoi(text);
    }

    fclose(f);
    return scale;
}

typedef struct
{
    unsigned char *data;
    size_t         used;
    size_t         capacity;
} cp_buffer;

static bool append(cp_buffer *buffer, const void *data, size_t length)
{
    if(length > (size_t)-1 - buffer->used) return false;

    size_t need = buffer->used + length;

    if(need > buffer->capacity)
    {
        size_t capacity = buffer->capacity ? buffer->capacity : 4096;

        while(capacity < need)
        {
            if(capacity > (size_t)-1 / 2)
            {
                capacity = need;
                break;
            }

            capacity *= 2;
        }

        unsigned char *bigger = realloc(buffer->data, capacity);

        if(!bigger) return false;

        buffer->data     = bigger;
        buffer->capacity = capacity;
    }

    memcpy(buffer->data + buffer->used, data, length);
    buffer->used += length;
    return true;
}

bool cp_settings_scale_write(const char *path, int scale)
{
    FILE       *input = fopen(path, "rb");
    cp_buffer   output = {0};
    const char *eol    = "\r\n";
    bool        eol_set = false;

    if(input)
    {
        char   line[512];
        size_t physical_start = 0;
        bool   continuation   = false;

        while(fgets(line, sizeof(line), input))
        {
            size_t length = strlen(line);
            char  *nl     = strchr(line, '\n');

            if(!continuation) physical_start = output.used;

            if(nl && !eol_set)
            {
                eol     = nl > line && nl[-1] == '\r' ? "\r\n" : "\n";
                eol_set = true;
            }

            const char *value;
            size_t      value_len;

            if(scale_key(line, &value, &value_len))
            {
                /* A recognized key in a long line's continuation is a key to SAPPHIRE too. Retract every
                 * chunk already copied for that physical line, then drop the rest of it. */
                if(continuation) output.used = physical_start;

                if(!nl)
                {
                    int ch;

                    while((ch = fgetc(input)) != EOF && ch != '\n')
                        ;
                }

                continuation = false;
                continue;
            }

            if(!append(&output, line, length)) goto fail;

            continuation = nl == NULL;
        }

        if(ferror(input)) goto fail;

        fclose(input);
        input = NULL;
    }

    unsigned char last = output.used ? output.data[output.used - 1] : 0;

    if(output.used && last != '\n')
    {
        if(last == '\r')
        {
            if(!append(&output, "\n", 1)) goto fail;
        }
        else if(!append(&output, eol, strlen(eol)))
            goto fail;
    }

    char key[64];
    int  length = snprintf(key, sizeof(key), "Scale=%d%s", scale, eol);

    if(length < 0 || (size_t)length >= sizeof(key) || !append(&output, key, (size_t)length)) goto fail;

    FILE *file = fopen(path, "wb");

    if(!file) goto fail;

    bool ok = fwrite(output.data, 1, output.used, file) == output.used;

    if(fclose(file)) ok = false;

    free(output.data);
    return ok;

fail:
    if(input) fclose(input);

    free(output.data);
    return false;
}