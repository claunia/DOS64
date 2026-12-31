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
 * @brief CPANEL's file formats: SAPPHIRE.INI's Scale key and LOADER.INI's resolution key (D409).
 *
 * SAPPHIRE.EXE recognizes only Scale= and scale= after leading whitespace, and reads them in 512-byte fgets()
 * chunks. The reader and writer here use that same recognizer; the writer removes every recognized key, including
 * empty and duplicate ones, and copies every other byte before appending one canonical key. LOADER.INI's reader
 * follows the loader's case-insensitive key and value parsing; its writer likewise removes every resolution key.
 */

#include "settings.h"

#include <ctype.h>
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
    if(!length) return true;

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

static bool loader_space(char c) { return c == ' ' || c == '\t' || c == '\r'; }

static bool folded_equal(const char *text, size_t length, const char *word)
{
    if(strlen(word) != length) return false;

    for(size_t i = 0; i < length; i++)
    {
        char a = text[i], b = word[i];

        if(a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if(b >= 'A' && b <= 'Z') b += 'a' - 'A';

        if(a != b) return false;
    }

    return true;
}

/** Whether a LOADER.INI line has a resolution key. Its value is trimmed as boot/src/config.c trims it. */
static bool resolution_key(const char *line, size_t length, const char **value, size_t *value_length)
{
    size_t start = 0, end = length;

    while(start < end && loader_space(line[start])) start++;
    while(end > start && loader_space(line[end - 1])) end--;

    if(start == end || line[start] == ';' || line[start] == '#' || line[start] == '[') return false;

    size_t equals = start;

    while(equals < end && line[equals] != '=') equals++;

    if(equals == end) return false;

    size_t key_end = equals;

    while(key_end > start && loader_space(line[key_end - 1])) key_end--;

    if(!folded_equal(line + start, key_end - start, "resolution")) return false;

    size_t at = equals + 1;

    while(at < end && loader_space(line[at])) at++;

    *value        = line + at;
    *value_length = end - at;
    return true;
}

static uint32_t resolution_number(const char **p, const char *end)
{
    uint32_t value = 0;

    while(*p < end && **p >= '0' && **p <= '9' && value < 100000) value = value * 10 + (uint32_t)(*(*p)++ - '0');

    return value;
}

/** 1 for keep, 2 for a nonzero WIDTHxHEIGHT, 0 for anything else, as the loader accepts them. */
static int resolution_value(const char *value, size_t length, uint32_t *width, uint32_t *height)
{
    if(folded_equal(value, length, "keep")) return 1;

    const char *p   = value;
    const char *end = value + length;
    uint32_t    w   = resolution_number(&p, end);
    uint32_t    h   = 0;

    if(p < end && (*p == 'x' || *p == 'X'))
    {
        p++;
        h = resolution_number(&p, end);
    }

    if(p != end || !w || !h) return 0;

    *width  = w;
    *height = h;
    return 2;
}

bool cp_settings_resolution_read(const uint8_t *data, size_t size, char *value, size_t value_size)
{
    size_t at    = 0;
    bool   found = false;

    if(!value || !value_size) return false;

    while(at < size)
    {
        size_t start = at;

        while(at < size && data[at] != '\n') at++;

        size_t end = at;

        if(at < size) at++;

        const char *text;
        size_t      length;

        if(!resolution_key((const char *)data + start, end - start, &text, &length)) continue;

        uint32_t width, height;
        int      kind = resolution_value(text, length, &width, &height);

        if(kind == 1)
        {
            if(value_size < 5) return false;

            memcpy(value, "keep", 5);
            found = true;
        }
        else if(kind == 2)
        {
            int written = snprintf(value, value_size, "%ux%u", (unsigned)width, (unsigned)height);

            if(written < 0 || (size_t)written >= value_size) return false;

            found = true;
        }
    }

    return found;
}

uint8_t *cp_settings_resolution_write(const uint8_t *data, size_t size, const char *resolution, size_t *output_size)
{
    cp_buffer   output  = {0};
    const char *eol     = "\r\n";
    bool        eol_set = false;
    uint32_t    width = 0, height = 0;
    bool        add = resolution && *resolution;

    *output_size = 0;

    if(add && resolution_value(resolution, strlen(resolution), &width, &height) != 2) return NULL;

    size_t at = 0;

    while(at < size)
    {
        size_t start = at, end = start;

        while(end < size && data[end] != '\n') end++;

        size_t next = end < size ? end + 1 : end;

        if(end < size && !eol_set)
        {
            eol     = end > start && data[end - 1] == '\r' ? "\r\n" : "\n";
            eol_set = true;
        }

        const char *value;
        size_t      value_length;

        if(!resolution_key((const char *)data + start, end - start, &value, &value_length))
        {
            if(!append(&output, data + start, next - start)) goto fail;
        }

        at = next;
    }

    if(add)
    {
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
        int  length = snprintf(key, sizeof(key), "resolution=%ux%u%s", (unsigned)width, (unsigned)height, eol);

        if(length < 0 || (size_t)length >= sizeof(key) || !append(&output, key, (size_t)length)) goto fail;
    }

    if(!output.data)
    {
        output.data = malloc(1);

        if(!output.data) goto fail;
    }

    *output_size = output.used;
    return output.data;

fail:
    free(output.data);
    return NULL;
}

void *cp_settings_read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");

    *size = 0;

    if(!f) return NULL;

    fseek(f, 0, SEEK_END);

    long  length = ftell(f);
    void *data   = length > 0 ? malloc((size_t)length) : NULL;

    fseek(f, 0, SEEK_SET);

    if(data && fread(data, 1, (size_t)length, f) != (size_t)length)
    {
        free(data);
        data = NULL;
    }

    fclose(f);

    if(data) *size = (size_t)length;

    return data;
}

void cp_settings_text_close(cp_text_file *file)
{
    config_text_free(&file->original);
    config_text_free(&file->text);
    memset(file, 0, sizeof(*file));
}

bool cp_settings_text_open(cp_text_file *file, const char *path, const char *backup)
{
    cp_settings_text_close(file);
    snprintf(file->path, sizeof(file->path), "%s", path);
    snprintf(file->backup, sizeof(file->backup), "%s", backup);

    FILE *existing = fopen(path, "rb");

    if(existing)
    {
        file->exists = true;
        fclose(existing);
    }

    size_t size = 0;
    void  *data = cp_settings_read_file(path, &size);
    bool   ok   = config_text_read(&file->original, data ? data : "", size);

    if(!ok) ok = config_text_read(&file->original, "", 0);

    if(ok) ok = config_text_copy(&file->text, &file->original);

    free(data);
    return ok;
}

bool cp_settings_text_changed(const cp_text_file *file) { return !config_text_equal(&file->original, &file->text); }

/** The line that starts Sapphire in @p text, SAPPHIRE or MAXVIEW, or -1. */
static long sapphire_line(const config_text *text)
{
    long line = config_find_command(text, "SAPPHIRE");

    return line >= 0 ? line : config_find_command(text, "MAXVIEW");
}

void cp_settings_keep_sapphire_last(cp_text_file *file)
{
    long was = sapphire_line(&file->original);
    long now = sapphire_line(&file->text);

    /* Sapphire does not return until it is left: a line added after it would wait for that. */
    if(was < 0 || (size_t)was + 1 != file->original.count || now < 0 || (size_t)now + 1 == file->text.count) return;

    char kept[512];

    snprintf(kept, sizeof(kept), "%s", file->text.lines[now]);
    config_text_remove(&file->text, (size_t)now, (size_t)now + 1);
    config_text_append(&file->text, kept);
}

bool cp_settings_text_write(cp_text_file *file)
{
    /* In AUTOEXEC.BAT, a line a category adds goes before Sapphire's when that was the last. */
    const char *name = strrchr(file->path, '\\');

    name = name ? name + 1 : file->path;

    bool autoexec = true;

    for(const char *a = name, *b = "AUTOEXEC.BAT"; autoexec && (*a || *b); a++, b++)
        autoexec = toupper((unsigned char)*a) == *b;

    if(autoexec) cp_settings_keep_sapphire_last(file);

    if(!cp_settings_text_changed(file)) return true;

    size_t length = 0;
    char  *data   = config_text_write(&file->text, &length);

    if(!data) return false;

    if(file->exists)
    {
        remove(file->backup);

        if(rename(file->path, file->backup) != 0)
        {
            free(data);
            return false;
        }
    }

    FILE *f  = fopen(file->path, "wb");
    bool  ok = f && fwrite(data, 1, length, f) == length;

    if(f && fclose(f)) ok = false;

    free(data);

    if(ok) file->exists = true;

    return ok;
}

static int ascii_nicmp(const char *a, const char *b, size_t length)
{
    for(size_t i = 0; i < length; i++)
    {
        int x = tolower((unsigned char)a[i]), y = tolower((unsigned char)b[i]);

        if(x != y || !x) return x - y;
    }

    return 0;
}

/** Whether @p line is ECHO OFF, with its @ or without, in any case and with any blanks. */
static bool text_echo_off_line(const char *line, bool *at)
{
    while(*line == ' ' || *line == '\t') line++;

    *at = *line == '@';
    line += *at;

    while(*line == ' ' || *line == '\t') line++;

    if(ascii_nicmp(line, "ECHO", 4)) return false;

    line += 4;

    if(*line != ' ' && *line != '\t') return false;

    while(*line == ' ' || *line == '\t') line++;

    if(ascii_nicmp(line, "OFF", 3)) return false;

    for(line += 3; *line == ' ' || *line == '\t'; line++) {}

    return !*line;
}

bool cp_settings_autoexec_echo_off(cp_text_file *file)
{
    if(!file->text.count || !cp_settings_text_changed(file)) return true;

    bool at;

    if(text_echo_off_line(file->text.lines[0], &at))
        return at ? true : config_text_replace(&file->text, 0, "@ECHO OFF");

    return config_text_insert(&file->text, 0, "@ECHO OFF");
}