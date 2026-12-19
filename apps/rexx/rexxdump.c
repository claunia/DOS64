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
 * @file rexxdump.c
 * @brief REXXDUMP: PC-DOS 7's tool that lists the variables of the REXX program that runs it, inside REXX (D225).
 *
 * PC-DOS 7's REXXDUMP.EXE reached the program's variables through a pointer REXX left in its PSP. A DOS64 program
 * cannot reach another's memory, so REXX runs the command REXXDUMP itself, when a program gives it to COMMAND.COM: it
 * shows PARSE SOURCE's string, then each variable of the current procedure as NAME="value", in alphabetical order,
 * compound ones with their stem, as STEM.TAIL.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rexx.h"
#include "rexxdump.h"

/** Whether @p length bytes at @p text are @p name, whatever their case. */
static int same(const char *text, int length, const char *name)
{
    if(length != (int)strlen(name)) return 0;

    for(int i = 0; i < length; i++)
        if(toupper((unsigned char)text[i]) != name[i]) return 0;

    return 1;
}

int dos64_rexx_is_dump(const streng *command)
{
    int start = 0, end = command->len;

    while(start < end && isspace((unsigned char)command->value[start])) start++;

    while(end > start && isspace((unsigned char)command->value[end - 1])) end--;

    // REXXDUMP, with .EXE or not, and nothing after it.
    return same(command->value + start, end - start, "REXXDUMP") ||
           same(command->value + start, end - start, "REXXDUMP.EXE");
}

/** A variable's line, NAME="value". */
static char *line_of(tsd_t *TSD, const streng *stem, cvariableptr box)
{
    streng       *number = NULL;
    const streng *value;

    if(box->flag & VFLAG_STR)
        value = box->value;
    else if(box->flag & VFLAG_NUM)
        value = number = str_norm(TSD, box->num, NULL);
    else
        return NULL;  // Dropped.

    size_t length = (stem ? (size_t)stem->len : 0) + (size_t)box->name->len + (size_t)value->len + 4;
    char  *line   = malloc(length);

    if(line)
        snprintf(line, length, "%.*s%.*s=\"%.*s\"", stem ? stem->len : 0, stem ? stem->value : "", box->name->len,
                 box->name->value, value->len, value->value);

    if(number) Free_stringTSD(number);

    return line;
}

/** The variable a box stands for: an exposed one's is in an outer procedure. */
static cvariableptr real(cvariableptr box)
{
    while(box && box->realbox) box = box->realbox;

    return box;
}

static int by_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static void add(char ***lines, size_t *count, size_t *room, char *line)
{
    if(!line) return;

    if(*count == *room)
    {
        size_t bigger = *room ? *room * 2 : 64;
        char **grown  = realloc(*lines, bigger * sizeof(**lines));

        if(!grown)
        {
            free(line);
            return;
        }

        *lines = grown;
        *room  = bigger;
    }

    (*lines)[(*count)++] = line;
}

void dos64_rexx_dump(tsd_t *TSD)
{
    const streng  *source = TSD->systeminfo->input_file;
    var_hashtable *vars   = TSD->currlevel->vars;
    char         **lines  = NULL;
    size_t         count = 0, room = 0;

    fflush(stdout);
    printf("Source info: %s %s %.*s\n", system_type(), invo_strings[TSD->systeminfo->invoked], source->len,
           source->value);

    for(unsigned i = 0; vars && i < vars->size; i++)
        for(cvariableptr box = vars->tbl[i]; box; box = box->next)
        {
            cvariableptr variable = real(box);

            if(!variable || !variable->name) continue;

            const streng *name = variable->name;

            if(!name->len || name->value[name->len - 1] != '.')
            {
                add(&lines, &count, &room, line_of(TSD, NULL, variable));
                continue;
            }

            // A stem: its own value, given to it as a whole, then its compound variables.
            add(&lines, &count, &room, line_of(TSD, NULL, variable));

            for(unsigned j = 0; variable->index && j < variable->index->size; j++)
                for(cvariableptr tail = variable->index->tbl[j]; tail; tail = tail->next)
                {
                    cvariableptr compound = real(tail);

                    if(compound && compound->name) add(&lines, &count, &room, line_of(TSD, name, compound));
                }
        }

    qsort(lines, count, sizeof(*lines), by_name);

    for(size_t i = 0; i < count; i++)
    {
        puts(lines[i]);
        free(lines[i]);
    }

    free(lines);
    fflush(stdout);
}