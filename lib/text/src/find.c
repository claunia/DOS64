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
 * @file find.c
 * @brief FIND's command line and its search for a string in a line.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include <text/find.h>

static bool is_blank(char c) { return c == ' ' || c == '\t'; }

/** Sets the switch @p name (@p length characters, after the /); false when there is no such switch. */
static bool set_switch(find_options *options, const char *name, size_t length)
{
    char upper[8];

    if(!length || length >= sizeof(upper)) return false;

    for(size_t i = 0; i < length; i++) upper[i] = (char)toupper((unsigned char)name[i]);

    upper[length] = '\0';

    if(length == 1)
    {
        switch(upper[0])
        {
            case 'V':
                options->invert = true;
                return true;
            case 'C':
                options->count = true;
                return true;
            case 'N':
                options->numbers = true;
                return true;
            case 'I':
                options->ignore_case = true;
                return true;
            case 'U':
                options->ignore_case = false;
                return true;
            case 'F':
                options->names_only = true;
                return true;
            case 'S':
                options->subdirs = true;
                return true;
            case 'B':  // DR-DOS: a heading for each file, with its lines below, which is how FIND always shows them.
                return true;
            case '?':
            case 'H':
                options->help = true;
                return true;
            default:
                return false;
        }
    }

    // Windows NT's: skip offline files, which DOS64 does not have.
    return !strcmp(upper, "OFF") || !strcmp(upper, "OFFLINE");
}

/** Takes a word that is not a switch from @p p into @p out, without its quotes; returns where it ends. */
static const char *take_word(const char *p, char *out, size_t *length)
{
    bool   quoted = false;
    size_t n      = 0;

    while(*p && (quoted || !is_blank(*p)))
    {
        if(*p == '"')
        {
            if(quoted && p[1] == '"')
            {
                out[n++] = '"';
                p += 2;
                continue;
            }

            quoted = !quoted;
            p++;
            continue;
        }

        out[n++] = *p++;
    }

    out[n]  = '\0';
    *length = n;

    return p;
}

int find_parse(const char *command_line, find_options *options)
{
    memset(options, 0, sizeof(*options));

    size_t line_length = strlen(command_line);
    char  *word        = malloc(line_length + 1);
    bool   have_string = false, bad_format = false;
    int    result = FIND_OK;

    if(!word) return FIND_NO_MEMORY;

    for(const char *p = command_line;;)
    {
        while(is_blank(*p)) p++;

        if(!*p) break;

        if(*p == '/')
        {
            // One or more switches in a word: /V/C.
            const char *end = p;

            while(*end && !is_blank(*end) && *end != '"') end++;

            while(p < end)
            {
                const char *name = ++p;

                while(p < end && *p != '/') p++;

                if(!set_switch(options, name, (size_t)(p - name)) && result == FIND_OK)
                {
                    size_t length = (size_t)(p - name) + 1;

                    if(length >= sizeof(options->bad_switch)) length = sizeof(options->bad_switch) - 1;

                    memcpy(options->bad_switch, name - 1, length);
                    options->bad_switch[length] = '\0';
                    result                      = FIND_INVALID_SWITCH;
                }
            }

            continue;
        }

        bool   quoted = *p == '"';
        size_t length;

        p = take_word(p, word, &length);

        if(!have_string)
        {
            have_string = true;

            if(!quoted) bad_format = true;

            options->string = malloc(length + 1);

            if(!options->string)
            {
                result = FIND_NO_MEMORY;
                break;
            }

            memcpy(options->string, word, length + 1);
            options->length = length;
            continue;
        }

        char **files = realloc(options->files, (options->file_count + 1) * sizeof(char *));
        char  *name  = malloc(length + 1);

        if(files) options->files = files;

        if(!files || !name)
        {
            free(name);
            result = FIND_NO_MEMORY;
            break;
        }

        memcpy(name, word, length + 1);
        options->files[options->file_count++] = name;
    }

    free(word);

    if(result != FIND_OK || options->help) return result;

    if(!have_string) return FIND_MISSING;

    return bad_format ? FIND_FORMAT : FIND_OK;
}

void find_options_free(find_options *options)
{
    for(size_t i = 0; i < options->file_count; i++) free(options->files[i]);

    free(options->files);
    free(options->string);
    memset(options, 0, sizeof(*options));
}

/** Whether the characters at @p text (@p length bytes) begin with @p string, without regard to case. */
static bool starts_folded(const char *text, size_t length, const char *string, size_t string_length,
                          const nls_codepage *codepage)
{
    size_t at = 0, s = 0, used;

    while(s < string_length)
    {
        if(at >= length) return false;

        uint32_t a = text_fold(text_decode(text + at, length - at, codepage, &used));

        at += used;

        uint32_t b = text_fold(text_decode(string + s, string_length - s, codepage, &used));

        s += used;

        if(a != b) return false;
    }

    return true;
}

bool find_in_line(const text_line *line, const char *string, size_t length, bool ignore_case,
                  const nls_codepage *codepage)
{
    if(!length || (length > line->length && !ignore_case)) return false;

    if(!ignore_case)
    {
        for(size_t at = 0; at + length <= line->length; at++)
            if(line->text[at] == string[0] && !memcmp(line->text + at, string, length)) return true;

        return false;
    }

    // At each character's start, as folding may change how many bytes a character takes.
    size_t used;

    for(size_t at = 0; at < line->length; at += used)
    {
        if(starts_folded(line->text + at, line->length - at, string, length, codepage)) return true;

        text_decode(line->text + at, line->length - at, codepage, &used);
    }

    return false;
}