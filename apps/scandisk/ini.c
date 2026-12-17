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
 * @file ini.c
 * @brief SCANDISK.INI: ScanDisk's settings, and what /CUSTOM does about each kind of problem.
 *
 * SCANDISK.INI has MS-DOS ScanDisk's sections and keys. [Environment] always applies: Display, NumPasses, LabelCheck
 * and Mouse; ScanTimeOut and LfnCheck are accepted, as DOS64 reports timeouts as read errors and always checks long
 * names. [Custom] applies with /CUSTOM: Surface, Undo, SaveLog, DriveSummary,
 * AllSummary, and the action for each kind of problem. Its keys for compressed drives (CheckHost and the DS_ ones) are
 * accepted and ignored, as DOS64 has no DoubleSpace.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "scandisk.h"

static const char *const kind_keys[KIND_COUNT] = {"Boot_Sector",  "FAT_Media",   "Mismatch_FAT",
                                                  "Okay_Entries", "Bad_Entries", "Bad_Chain",
                                                  "Crosslinks",   "LostClust",   "Bad_Clusters"};

void ini_defaults(scan_ini *ini)
{
    memset(ini, 0, sizeof(*ini));
    ini->display       = 'A';
    ini->passes        = 1;
    ini->label_check   = true;
    ini->mouse         = true;
    ini->drive_summary = 'A';
    ini->all_summary   = 'A';
    ini->surface       = 'N';
    ini->save_log      = 'F';
    ini->undo          = false;

    for(int k = 0; k < KIND_COUNT; k++) ini->actions[k] = ACTION_PROMPT;
}

/** The value's first letter, upper case, when it is one of @p values; 0 otherwise. */
static char choice(const char *value, const char *const *values)
{
    for(int i = 0; values[i]; i++)
        if(!dos64_stricmp(value, values[i])) return (char)toupper((unsigned char)values[i][0]);

    return 0;
}

static bool on_off(const char *value, bool *out)
{
    if(!dos64_stricmp(value, "On"))
        *out = true;
    else if(!dos64_stricmp(value, "Off"))
        *out = false;
    else
        return false;

    return true;
}

static char *trim(char *text)
{
    while(isspace((unsigned char)*text)) text++;

    size_t n = strlen(text);

    while(n && isspace((unsigned char)text[n - 1])) text[--n] = '\0';

    return text;
}

static void environment(scan_ini *ini, const char *key, const char *value)
{
    if(!dos64_stricmp(key, "Display"))
    {
        char c = choice(value, (const char *const[]){"Auto", "Mono", "Color", "Off", NULL});

        if(c) ini->display = c;
    }
    else if(!dos64_stricmp(key, "NumPasses"))
    {
        long passes = strtol(value, NULL, 10);

        if(passes >= 1 && passes <= 65535) ini->passes = (unsigned)passes;
    }
    else if(!dos64_stricmp(key, "LabelCheck"))
        on_off(value, &ini->label_check);
    else if(!dos64_stricmp(key, "Mouse"))
        on_off(value, &ini->mouse);
}

static void custom(scan_ini *ini, const char *key, const char *value)
{
    static const char *const summary[] = {"Auto", "On", "Off", NULL};

    if(!dos64_stricmp(key, "DriveSummary") || !dos64_stricmp(key, "AllSummary"))
    {
        char c = choice(value, summary);

        // Off and On share their letter: Off is 'F'.
        if(c == 'O' && !dos64_stricmp(value, "Off")) c = 'F';
        if(c) *(!dos64_stricmp(key, "DriveSummary") ? &ini->drive_summary : &ini->all_summary) = c;
    }
    else if(!dos64_stricmp(key, "Surface"))
    {
        char c = choice(value, (const char *const[]){"Never", "Always", "Prompt", NULL});

        if(c) ini->surface = c;
    }
    else if(!dos64_stricmp(key, "SaveLog"))
    {
        if(!dos64_stricmp(value, "Off"))
            ini->save_log = 'F';
        else if(!dos64_stricmp(value, "Append"))
            ini->save_log = 'A';
        else if(!dos64_stricmp(value, "Overwrite"))
            ini->save_log = 'O';
    }
    else if(!dos64_stricmp(key, "Undo"))
        ini->undo = !dos64_stricmp(value, "Prompt");
    else
        for(int k = 0; k < KIND_COUNT; k++)
        {
            if(dos64_stricmp(key, kind_keys[k])) continue;

            static const char *const names[] = {"Prompt", "Fix", "Skip", "Quit", "Save", "Delete", NULL};

            for(int a = 0; names[a]; a++)
                if(!dos64_stricmp(value, names[a])) ini->actions[k] = (scan_action)a;
        }
}

bool ini_read(scan_ini *ini, const char *path)
{
    FILE *file = fopen(path, "r");

    if(!file) return false;

    char line[256], section[32] = "";

    while(fgets(line, sizeof(line), file))
    {
        char *comment = strchr(line, ';');

        if(comment) *comment = '\0';

        char *text = trim(line);

        if(*text == '[')
        {
            char *end = strchr(text, ']');

            if(end) *end = '\0';

            snprintf(section, sizeof(section), "%s", text + 1);
            continue;
        }

        char *equals = strchr(text, '=');

        if(!equals) continue;

        *equals           = '\0';
        const char *key   = trim(text);
        const char *value = trim(equals + 1);

        if(!dos64_stricmp(section, "Environment"))
            environment(ini, key, value);
        else if(!dos64_stricmp(section, "Custom"))
            custom(ini, key, value);
    }

    fclose(file);
    return true;
}

problem_kind problem_kind_of(fs_check_area area, const char *problem, const char *fix)
{
    if(strstr(problem, "surface scan")) return KIND_BAD_CLUSTERS;

    switch(area)
    {
        case FS_AREA_BOOT:
            return KIND_BOOT_SECTOR;
        case FS_AREA_FAT:
            return strstr(problem, "media") ? KIND_FAT_MEDIA : KIND_MISMATCH_FAT;
        case FS_AREA_DIRECTORIES:
            return fix && !strncmp(fix, "Delete", 6) ? KIND_BAD_ENTRIES : KIND_OKAY_ENTRIES;
        case FS_AREA_FILES:
            return strstr(problem, "cross-linked") ? KIND_CROSSLINKS : KIND_BAD_CHAIN;
        default:
            return strstr(problem, "lost clusters") ? KIND_LOST_CLUSTERS : KIND_MISMATCH_FAT;
    }
}

int custom_answer(scan_job *job, fs_check_area area, const char *problem, const char *fix, const char *other)
{
    if(!job->options->custom) return -1;

    switch(job->options->ini.actions[problem_kind_of(area, problem, fix)])
    {
        case ACTION_FIX:
        case ACTION_SAVE:
            return FS_FIX_REPAIR;
        case ACTION_DELETE:
            // Lost clusters are freed the other way; a damaged entry is deleted, its one way.
            return other ? FS_FIX_OTHER : FS_FIX_REPAIR;
        case ACTION_SKIP:
            return FS_FIX_SKIP;
        case ACTION_QUIT:
            job->quit = true;
            return FS_FIX_SKIP;
        default:
            return -1;
    }
}

bool undo_wanted(const scan_job *job)
{
    if(job->options->autofix) return false;

    return !job->options->custom || job->options->ini.undo;
}