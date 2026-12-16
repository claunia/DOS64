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
 * @file environment.c
 * @brief COMMAND.COM's environment: the variables it keeps and gives programs.
 *
 * Names are kept in upper case, as DOS has them, and found whatever their case.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "command.h"

#define MAX_VARIABLES 512

static char *variables[MAX_VARIABLES];  ///< NAME=value, each from malloc.
static int   count;
static char *block;  ///< The last block made for a program.

static int find(const char *name, size_t length)
{
    for(int i = 0; i < count; i++)
        if(!strncasecmp(variables[i], name, length) && variables[i][length] == '=') return i;

    return -1;
}

void env_init(char **envp)
{
    for(int i = 0; envp && envp[i]; i++)
    {
        // CONFIG.SYS's SET lines come as the bytes they were written in.
        char variable[LINE_MAX_BYTES];

        snprintf(variable, sizeof(variable), "%s", envp[i]);
        line_to_utf8(variable, sizeof(variable));

        const char *equals = strchr(variable, '=');

        if(equals) env_set(variable, (size_t)(equals - variable), equals + 1);
    }
}

const char *env_get(const char *name, size_t length)
{
    int i = find(name, length);

    return i < 0 ? NULL : variables[i] + length + 1;
}

bool env_set(const char *name, size_t length, const char *value)
{
    int i = find(name, length);

    if(i >= 0)
    {
        free(variables[i]);
        variables[i] = variables[--count];
    }

    if(!value || !*value) return true;

    if(count == MAX_VARIABLES) return false;

    size_t size     = length + 1 + strlen(value) + 1;
    char  *variable = malloc(size);

    if(!variable) return false;

    for(size_t j = 0; j < length; j++) variable[j] = (char)toupper((unsigned char)name[j]);

    variable[length] = '=';
    strcpy(variable + length + 1, value);
    variables[count++] = variable;

    return true;
}

const char *env_block(void)
{
    size_t size = 1;

    for(int i = 0; i < count; i++) size += strlen(variables[i]) + 1;

    free(block);
    block = malloc(size);

    if(!block) return NULL;

    char *at = block;

    for(int i = 0; i < count; i++)
    {
        size_t length = strlen(variables[i]) + 1;

        memcpy(at, variables[i], length);
        at += length;
    }

    *at = '\0';

    return block;
}

void env_list(void)
{
    for(int i = 0; i < count; i++) out_print("%s\n", variables[i]);
}

void env_list_paged(pager *page)
{
    for(int i = 0; i < count; i++)
    {
        out_print("%s\n", variables[i]);

        if(!pager_line(page)) break;
    }
}

int env_count(void) { return count; }

const char *env_entry(int index) { return index >= 0 && index < count ? variables[index] : NULL; }

char **env_save(int *saved)
{
    char **copy = malloc(sizeof(char *) * (size_t)(count ? count : 1));

    *saved = 0;

    if(!copy) return NULL;

    for(int i = 0; i < count; i++)
        if((copy[*saved] = strdup(variables[i]))) (*saved)++;

    return copy;
}

void env_restore(char **saved, int saved_count)
{
    for(int i = 0; i < count; i++) free(variables[i]);

    count = 0;

    for(int i = 0; i < saved_count && count < MAX_VARIABLES; i++) variables[count++] = saved[i];

    free(saved);
}