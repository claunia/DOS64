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
 * @file edit.c
 * @brief CONFIGURE's edits of CONFIG.SYS and AUTOEXEC.BAT, every other line kept as it was.
 */

#include "edit.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool grow(config_text *text)
{
    if(text->count < text->capacity) return true;

    size_t capacity = text->capacity ? text->capacity * 2 : 32;
    char **more     = realloc(text->lines, capacity * sizeof(*more));

    if(!more) return false;

    text->lines    = more;
    text->capacity = capacity;
    return true;
}

/** Puts a copy of @p line at @p index, moving those after it down. */
static bool insert(config_text *text, size_t index, const char *line)
{
    char *copy = malloc(strlen(line) + 1);

    if(!copy || !grow(text))
    {
        free(copy);
        return false;
    }

    strcpy(copy, line);
    memmove(&text->lines[index + 1], &text->lines[index], (text->count - index) * sizeof(char *));
    text->lines[index] = copy;
    text->count++;
    return true;
}

static void remove_line(config_text *text, size_t index)
{
    free(text->lines[index]);
    memmove(&text->lines[index], &text->lines[index + 1], (text->count - index - 1) * sizeof(char *));
    text->count--;
}

static bool replace(config_text *text, size_t index, const char *line)
{
    char *copy = malloc(strlen(line) + 1);

    if(!copy) return false;

    strcpy(copy, line);
    free(text->lines[index]);
    text->lines[index] = copy;
    return true;
}

bool config_text_read(config_text *text, const char *data, size_t length)
{
    const char *end = data + length;

    memset(text, 0, sizeof(*text));

    // DOS's line ends, unless the file has a line ended by LF alone.
    text->crlf = true;

    // DOS's end of file, Ctrl+Z, ends the text.
    const char *eof = memchr(data, 0x1A, length);

    if(eof) end = eof;

    while(data < end)
    {
        const char *newline = memchr(data, '\n', (size_t)(end - data));
        size_t      line    = (size_t)((newline ? newline : end) - data);
        size_t      next    = line + (newline ? 1 : 0);

        if(line && data[line - 1] == '\r')
            line--;
        else if(newline)
            text->crlf = false;

        char *copy = malloc(line + 1);

        if(!copy || !grow(text))
        {
            free(copy);
            config_text_free(text);
            return false;
        }

        memcpy(copy, data, line);
        copy[line]                 = 0;
        text->lines[text->count++] = copy;
        data += next;
    }

    return true;
}

char *config_text_write(const config_text *text, size_t *length)
{
    const char *ending = text->crlf ? "\r\n" : "\n";
    size_t      size   = 1;

    for(size_t i = 0; i < text->count; i++) size += strlen(text->lines[i]) + strlen(ending);

    char *out = malloc(size), *at = out;

    if(!out) return NULL;

    for(size_t i = 0; i < text->count; i++) at += strlen(strcpy(at, text->lines[i])), at += strlen(strcpy(at, ending));

    *at     = 0;
    *length = (size_t)(at - out);
    return out;
}

void config_text_free(config_text *text)
{
    for(size_t i = 0; i < text->count; i++) free(text->lines[i]);

    free(text->lines);
    memset(text, 0, sizeof(*text));
}

bool config_text_copy(config_text *to, const config_text *from)
{
    memset(to, 0, sizeof(*to));
    to->crlf = from->crlf;

    if(!from->count) return true;

    to->lines = malloc(from->count * sizeof(*to->lines));

    if(!to->lines) return false;

    to->capacity = from->count;

    for(; to->count < from->count; to->count++)
        if(!(to->lines[to->count] = strdup(from->lines[to->count])))
        {
            config_text_free(to);
            return false;
        }

    return true;
}

bool config_text_diff(const config_text *before, const config_text *after, config_diff_line out, void *context)
{
    size_t n = before->count, m = after->count;

    // common[i][j]: the longest common lines of before's lines from i and after's from j.
    unsigned *common = calloc((n + 1) * (m + 1), sizeof(*common));

    if(!common) return false;

#define COMMON(i, j) common[(i) * (m + 1) + (j)]

    for(size_t i = n; i-- > 0;)
        for(size_t j = m; j-- > 0;)
            COMMON(i, j) = !strcmp(before->lines[i], after->lines[j])
                               ? COMMON(i + 1, j + 1) + 1
                               : (COMMON(i + 1, j) > COMMON(i, j + 1) ? COMMON(i + 1, j) : COMMON(i, j + 1));

    size_t i = 0, j = 0;

    while(i < n || j < m)
        if(i < n && j < m && !strcmp(before->lines[i], after->lines[j]))
        {
            i++;
            j++;
        }
        else if(i < n && (j == m || COMMON(i + 1, j) >= COMMON(i, j + 1)))
            out(context, '-', before->lines[i++]);  // A line changed: what it was first, then what it becomes.
        else
            out(context, '+', after->lines[j++]);

#undef COMMON
    free(common);
    return true;
}

/** Compares @p length bytes without regard to ASCII's case, as compare_folded(), which ISO C lacks. */
static int compare_folded(const char *a, const char *b, size_t length)
{
    for(size_t i = 0; i < length; i++)
    {
        int x = tolower((unsigned char)a[i]), y = tolower((unsigned char)b[i]);

        if(x != y || !x) return x - y;
    }

    return 0;
}

static const char *skip_spaces(const char *s)
{
    while(*s == ' ' || *s == '\t') s++;

    return s;
}

/** Whether a CONFIG.SYS line starts a block, [name]; its name, in @p name, when it does. */
static bool block_header(const char *line, char *name, size_t size)
{
    line = skip_spaces(line);

    if(*line != '[') return false;

    const char *close = strchr(line, ']');

    if(!close) return false;

    size_t length = (size_t)(close - line - 1);

    if(length >= size) length = size - 1;

    memcpy(name, line + 1, length);
    name[length] = 0;
    return true;
}

/** Whether line @p index of CONFIG.SYS is in its common part: before the first block, or in a [COMMON] one. */
static bool in_common(const config_text *text, size_t index)
{
    bool common = true;

    for(size_t i = 0; i <= index && i < text->count; i++)
    {
        char name[32];

        if(block_header(text->lines[i], name, sizeof(name)))
            common = strlen(name) == 6 && !compare_folded(name, "COMMON", 6);
    }

    return common;
}

/** Whether a CONFIG.SYS line sets @p name, as NAME=, NAME?= or NAME =; @p value gets what follows the =. */
static bool sets(const char *line, const char *name, const char **value)
{
    size_t length = strlen(name);

    line = skip_spaces(line);

    if(compare_folded(line, name, length)) return false;

    line = skip_spaces(line + length);

    if(*line == '?') line = skip_spaces(line + 1);

    if(*line != '=') return false;

    *value = skip_spaces(line + 1);
    return true;
}

long config_find_directive(const config_text *text, const char *name)
{
    const char *value;

    for(size_t i = 0; i < text->count; i++)
        if(sets(text->lines[i], name, &value) && in_common(text, i)) return (long)i;

    return -1;
}

bool config_directive_value(const config_text *text, const char *name, char *value, size_t size)
{
    long        i = config_find_directive(text, name);
    const char *v;

    if(i < 0 || !size) return false;

    sets(text->lines[i], name, &v);

    size_t length = strlen(v);

    while(length && (v[length - 1] == ' ' || v[length - 1] == '\t')) length--;

    if(length >= size) length = size - 1;

    memcpy(value, v, length);
    value[length] = 0;
    return true;
}

/** Where a new line of the common part goes: after its last line, the last [COMMON] block's or the lines before the
 * first block. */
static size_t common_end(const config_text *text)
{
    size_t end = 0;

    for(size_t i = 0; i < text->count; i++)
        if(in_common(text, i))
        {
            char name[32];

            // Blank lines at a part's end stay after what is added.
            if(*skip_spaces(text->lines[i]) || block_header(text->lines[i], name, sizeof(name))) end = i + 1;
        }

    return end;
}

bool config_set_directive(config_text *text, const char *name, const char *value)
{
    char *line = malloc(strlen(name) + strlen(value) + 2);

    if(!line) return false;

    strcpy(line, name);
    strcat(line, "=");
    strcat(line, value);

    long i  = config_find_directive(text, name);
    bool ok = i >= 0 ? replace(text, (size_t)i, line) : insert(text, common_end(text), line);

    free(line);
    return ok;
}

void config_remove_directive(config_text *text, const char *name)
{
    long i;

    while((i = config_find_directive(text, name)) >= 0) remove_line(text, (size_t)i);
}

/** Whether an AUTOEXEC.BAT line runs @p program. */
static bool runs(const char *line, const char *program)
{
    line = skip_spaces(line);

    if(*line == '@') line = skip_spaces(line + 1);

    // LOADHIGH and LH load the program that follows.
    for(int pass = 0; pass < 2; pass++)
    {
        size_t word = strcspn(line, " \t");

        if((word == 2 && !compare_folded(line, "LH", 2)) || (word == 8 && !compare_folded(line, "LOADHIGH", 8)))
            line = skip_spaces(line + word);
    }

    size_t      word = strcspn(line, " \t/");
    const char *base = line;

    // An assignment, as PATH=..., runs no program: its value's last name is not a command.
    if(memchr(line, '=', word)) return false;

    for(size_t i = 0; i < word; i++)
        if(line[i] == '\\' || line[i] == ':') base = line + i + 1;

    size_t length = (size_t)(line + word - base);
    size_t dot    = strcspn(base, ".");

    if(dot < length) length = dot;

    return length == strlen(program) && !compare_folded(base, program, length);
}

static const char *const device_names[]  = {"DEVICE", "DEVICEHIGH", "HIDEVICE", NULL};
static const char *const install_names[] = {"INSTALL", "INSTALLHIGH", NULL};
static const char *const ifs_names[]     = {"IFS", NULL};

/** What a line of CONFIG.SYS loads when it sets one of @p names: its value, or NULL when the line is not one. */
static const char *loads(const char *line, const char *const *names)
{
    const char *value;

    for(size_t i = 0; names[i]; i++)
        if(sets(line, names[i], &value)) return value;

    return NULL;
}

static const char *device_value(const char *line) { return loads(line, device_names); }

/** The line of the common part that sets one of @p names to @p program, or -1. */
static long find_loaded(const config_text *text, const char *const *names, const char *program)
{
    for(size_t i = 0; i < text->count; i++)
    {
        const char *value = loads(text->lines[i], names);

        if(value && runs(value, program) && in_common(text, i)) return (long)i;
    }

    return -1;
}

long config_find_device(const config_text *text, const char *driver) { return find_loaded(text, device_names, driver); }

long config_find_ifs(const config_text *text, const char *driver) { return find_loaded(text, ifs_names, driver); }

bool config_set_ifs(config_text *text, const char *driver, const char *line)
{
    long i = config_find_ifs(text, driver);

    return i >= 0 ? replace(text, (size_t)i, line) : insert(text, common_end(text), line);
}

bool config_set_ifs_before(config_text *text, const char *driver, const char *line, const char *before)
{
    long i = config_find_ifs(text, driver), b = config_find_ifs(text, before);

    if(i >= 0) return replace(text, (size_t)i, line);

    return b >= 0 ? insert(text, (size_t)b, line) : insert(text, common_end(text), line);
}

void config_remove_ifs(config_text *text, const char *driver)
{
    long i;

    while((i = config_find_ifs(text, driver)) >= 0) remove_line(text, (size_t)i);
}

long config_find_install(const config_text *text, const char *program)
{ return find_loaded(text, install_names, program); }

bool config_set_install(config_text *text, const char *program, const char *line)
{
    long i = config_find_install(text, program);

    return i >= 0 ? replace(text, (size_t)i, line) : insert(text, common_end(text), line);
}

void config_remove_install(config_text *text, const char *program)
{
    long i;

    while((i = config_find_install(text, program)) >= 0) remove_line(text, (size_t)i);
}

bool config_device_arguments(const config_text *text, const char *driver, char *arguments, size_t size)
{
    long i = config_find_device(text, driver);

    if(i < 0 || !size) return false;

    const char *value  = device_value(text->lines[i]);
    const char *after  = skip_spaces(value + strcspn(value, " \t"));
    size_t      length = strlen(after);

    while(length && (after[length - 1] == ' ' || after[length - 1] == '\t')) length--;

    if(length >= size) length = size - 1;

    memcpy(arguments, after, length);
    arguments[length] = 0;
    return true;
}

bool config_set_device(config_text *text, const char *driver, const char *line)
{
    long i = config_find_device(text, driver);

    return i >= 0 ? replace(text, (size_t)i, line) : insert(text, common_end(text), line);
}

void config_remove_device(config_text *text, const char *driver)
{
    long i;

    while((i = config_find_device(text, driver)) >= 0) remove_line(text, (size_t)i);
}

long config_find_command(const config_text *text, const char *program)
{
    for(size_t i = 0; i < text->count; i++)
        if(runs(text->lines[i], program)) return (long)i;

    return -1;
}

bool config_set_command(config_text *text, const char *program, const char *line)
{
    long i = config_find_command(text, program);

    return i >= 0 ? replace(text, (size_t)i, line) : insert(text, text->count, line);
}

void config_remove_command(config_text *text, const char *program)
{
    long i;

    while((i = config_find_command(text, program)) >= 0) remove_line(text, (size_t)i);
}

/** Whether an AUTOEXEC.BAT line is the first start's: IF EXIST <drive>:\1STBOOT, then @p program run. */
static bool first_boot_line(const char *line, const char *program)
{
    line = skip_spaces(line);

    if(*line == '@') line = skip_spaces(line + 1);

    if(compare_folded(line, "IF", 2) || (line[2] != ' ' && line[2] != '\t')) return false;

    line = skip_spaces(line + 2);

    if(compare_folded(line, "EXIST", 5) || (line[5] != ' ' && line[5] != '\t')) return false;

    line = skip_spaces(line + 5);

    // The file tested: its name, after its drive and directory, is the marker's.
    size_t      word = strcspn(line, " \t");
    const char *base = line;

    for(size_t i = 0; i < word; i++)
        if(line[i] == '\\' || line[i] == ':') base = line + i + 1;

    size_t marker = strlen(CONFIG_FIRST_BOOT);

    if((size_t)(line + word - base) != marker || compare_folded(base, CONFIG_FIRST_BOOT, marker)) return false;

    return runs(skip_spaces(line + word), program);
}

bool config_remove_first_boot(config_text *text, const char *program)
{
    bool found = false;

    for(size_t i = text->count; i-- > 0;)
        if(first_boot_line(text->lines[i], program))
        {
            remove_line(text, i);
            found = true;
        }

    return found;
}

/** The first argument of a line that runs a program: what follows the program's name. */
static const char *first_argument(const char *line)
{
    line = skip_spaces(line);

    if(*line == '@') line = skip_spaces(line + 1);

    for(int pass = 0; pass < 2; pass++)
    {
        size_t word = strcspn(line, " \t");

        if((word == 2 && !compare_folded(line, "LH", 2)) || (word == 8 && !compare_folded(line, "LOADHIGH", 8)))
            line = skip_spaces(line + word);
    }

    return skip_spaces(line + strcspn(line, " \t/"));
}

long config_find_command_for(const config_text *text, const char *program, const char *argument)
{
    size_t length = strlen(argument);

    for(size_t i = 0; i < text->count; i++)
    {
        if(!runs(text->lines[i], program)) continue;

        const char *first = first_argument(text->lines[i]);

        if(!compare_folded(first, argument, length) && strchr(" \t:", first[length])) return (long)i;
    }

    return -1;
}

bool config_set_command_for(config_text *text, const char *program, const char *argument, const char *line)
{
    long i = config_find_command_for(text, program, argument);

    return i >= 0 ? replace(text, (size_t)i, line) : insert(text, text->count, line);
}

void config_remove_command_for(config_text *text, const char *program, const char *argument)
{
    long i;

    while((i = config_find_command_for(text, program, argument)) >= 0) remove_line(text, (size_t)i);
}

/// INI files.

/**
 * Whether line @p index of an INI file is in [@p section]; the lines before the first section are in "", as COMMAND.INI
 * reads them. Every line is in a NULL section, for files whose settings may sit anywhere, as LOADER.INI.
 */
static bool in_section(const config_text *text, size_t index, const char *section)
{
    if(!section) return true;

    bool in = !*section;

    for(size_t i = 0; i <= index && i < text->count; i++)
    {
        char name[64];

        if(block_header(text->lines[i], name, sizeof(name)))
            in = strlen(name) == strlen(section) && !compare_folded(name, section, strlen(section));
    }

    return in;
}

/** The line of [@p section] that sets @p key, or -1. */
static long find_key(const config_text *text, const char *section, const char *key)
{
    const char *value;

    for(size_t i = 0; i < text->count; i++)
        if(sets(text->lines[i], key, &value) && in_section(text, i, section)) return (long)i;

    return -1;
}

bool config_ini_value(const config_text *text, const char *section, const char *key, char *value, size_t size)
{
    long        i = find_key(text, section, key);
    const char *v;

    if(i < 0 || !size) return false;

    sets(text->lines[i], key, &v);

    size_t length = strlen(v);

    while(length && (v[length - 1] == ' ' || v[length - 1] == '\t')) length--;

    if(length >= size) length = size - 1;

    memcpy(value, v, length);
    value[length] = 0;
    return true;
}

bool config_ini_set(config_text *text, const char *section, const char *key, const char *value)
{
    size_t length = strlen(key) + strlen(value) + 2;
    char  *line   = malloc(length);

    if(!line) return false;

    snprintf(line, length, "%s=%s", key, value);

    long i  = find_key(text, section, key);
    bool ok = true;

    if(i >= 0)
        ok = replace(text, (size_t)i, line);
    else
    {
        // After the section's last line that is not blank, so that the blank line before the next one stays.
        long last = -1;

        for(size_t k = 0; k < text->count; k++)
        {
            if(in_section(text, k, section) && *skip_spaces(text->lines[k])) last = (long)k;
        }

        if(last < 0 && !section)
            last = (long)text->count - 1;
        else if(last < 0 && !*section)
            last = -1;  // The lines before any section: the file's start.
        else if(last < 0)
        {
            size_t header_length = strlen(section) + 3;
            char  *header        = malloc(header_length);

            ok = header != NULL;

            if(ok) snprintf(header, header_length, "[%s]", section);

            if(ok && text->count && *skip_spaces(text->lines[text->count - 1])) ok = insert(text, text->count, "");

            ok   = ok && insert(text, text->count, header);
            last = (long)text->count - 1;
            free(header);
        }

        ok = ok && insert(text, (size_t)last + 1, line);
    }

    free(line);
    return ok;
}

void config_ini_remove(config_text *text, const char *section, const char *key)
{
    long i;

    while((i = find_key(text, section, key)) >= 0) remove_line(text, (size_t)i);
}

bool config_text_append(config_text *text, const char *line) { return insert(text, text->count, line); }

void config_text_remove(config_text *text, size_t from, size_t to)
{
    for(size_t i = to < text->count ? to : text->count; i > from; i--) remove_line(text, i - 1);
}

bool config_text_replace(config_text *text, size_t index, const char *line)
{ return index < text->count && replace(text, index, line); }

bool config_text_equal(const config_text *a, const config_text *b)
{
    if(a->count != b->count) return false;

    for(size_t i = 0; i < a->count; i++)
        if(strcmp(a->lines[i], b->lines[i])) return false;

    return true;
}

bool config_text_insert(config_text *text, size_t index, const char *line)
{ return index <= text->count && insert(text, index, line); }