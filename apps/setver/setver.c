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
 * @file setver.c
 * @brief SETVER: the DOS version the VDM tells particular DOS programs (D194).
 *
 *     SETVER [drive:path]
 *     SETVER [drive:path] filename n.nn
 *     SETVER [drive:path] filename /DELETE [/QUIET]
 *
 * The table is \DOS64\VDM\SETVER.INI, beside the VDM, which reads it when it starts a program and gives each program
 * it loads, children included, the version the table has for its file name, as MS-DOS's SETVER did; a change takes
 * effect the next time the program starts. MS-DOS kept the table inside SETVER.EXE, which drive:path named; it is
 * accepted, as the table here is the VDM's. Native DOS64 programs are not affected.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>

#define ENTRIES 256

/** MS-DOS's exit codes. */
enum
{
    EXIT_OK         = 0,
    EXIT_SWITCH     = 1,
    EXIT_FILENAME   = 2,
    EXIT_VERSION    = 4,
    EXIT_NOT_FOUND  = 5,
    EXIT_TOO_MANY   = 8,
    EXIT_MISSING    = 9,
    EXIT_READ       = 10,
    EXIT_TABLE_FULL = 13,
    EXIT_WRITE      = 14,
};

typedef struct
{
    char     name[13];
    unsigned major, minor;
} entry;

static entry    table[ENTRIES];
static unsigned count;
static char     table_path[512];

static void usage(void)
{
    printf("Sets the DOS version the VDM tells a DOS program.\n\n"
           "SETVER [drive:path]\n"
           "SETVER [drive:path] filename n.nn\n"
           "SETVER [drive:path] filename /DELETE [/QUIET]\n\n"
           "  drive:path  Accepted: the table is the VDM's, \\DOS64\\VDM\\SETVER.INI.\n"
           "  filename    The program's file name, such as GAME.EXE, without a path.\n"
           "  n.nn        The DOS version to tell it, from 2.11 to 9.99.\n"
           "  /DELETE, /D Takes the program out of the table.\n"
           "  /QUIET      With /DELETE, says nothing.\n\n"
           "SETVER alone lists the table. A change takes effect the next time the\n"
           "program starts; programs not in the table get VDM.INI's [dos] ver.\n");
}

/** \DOS64\VDM\SETVER.INI, from SETVER.EXE's own directory. */
static void locate_table(void)
{
    const char *program = dos64_get_pib()->program;
    const char *slash   = program ? strrchr(program, '\\') : NULL;

    snprintf(table_path, sizeof(table_path), "%.*sVDM\\SETVER.INI", slash ? (int)(slash - program + 1) : 0,
             program ? program : "");
}

static char *trim(char *text)
{
    while(*text == ' ' || *text == '\t') text++;

    size_t n = strlen(text);

    while(n && (text[n - 1] == ' ' || text[n - 1] == '\t' || text[n - 1] == '\r' || text[n - 1] == '\n'))
        text[--n] = '\0';

    return text;
}

/** Reads the table: false when it is there but cannot be read. A table not there yet is empty. */
static bool read_table(void)
{
    FILE *f = fopen(table_path, "r");
    char  line[256];

    if(!f) return dos64_get_attributes(table_path) < 0;

    while(fgets(line, sizeof(line), f) && count < ENTRIES)
    {
        char    *text  = trim(line);
        char    *equal = strchr(text, '=');
        unsigned major, minor;

        if(!*text || *text == ';' || *text == '[' || !equal) continue;

        *equal = '\0';

        if(sscanf(equal + 1, " %u.%u", &major, &minor) != 2) continue;

        snprintf(table[count].name, sizeof(table[count].name), "%s", trim(text));
        table[count].major = major;
        table[count].minor = minor;
        count++;
    }

    fclose(f);
    return true;
}

static bool write_table(void)
{
    FILE *f  = fopen(table_path, "w");
    bool  ok = f != NULL &&
               fprintf(f, "; SETVER's table: the DOS version the VDM tells each program, by its file name.\n") > 0;

    for(unsigned i = 0; ok && i < count; i++)
        ok = fprintf(f, "%s=%u.%02u\n", table[i].name, table[i].major, table[i].minor) > 0;

    if(f) ok = fclose(f) == 0 && ok;

    return ok;
}

static int find(const char *name)
{
    for(unsigned i = 0; i < count; i++)
        if(!dos64_stricmp(table[i].name, name)) return (int)i;

    return -1;
}

/** An 8.3 file name without a path, made upper case: false when it is not one. */
static bool file_name(const char *text, char *out)
{
    const char *dot  = strchr(text, '.');
    size_t      base = dot ? (size_t)(dot - text) : strlen(text);
    size_t      ext  = dot ? strlen(dot + 1) : 0;

    if(!base || base > 8 || ext > 3 || (dot && strchr(dot + 1, '.')) || strpbrk(text, "\\/:*?\"<>|+=;,[] "))
        return false;

    size_t i = 0;

    for(; text[i]; i++) out[i] = (char)toupper((unsigned char)text[i]);

    out[i] = '\0';
    return true;
}

/** n.nn from 2.11 to 9.99: false when it is not. */
static bool parse_version(const char *text, unsigned *major, unsigned *minor)
{
    char *end;

    if(!isdigit((unsigned char)text[0]) || text[1] != '.' || !isdigit((unsigned char)text[2])) return false;

    *major = (unsigned)(text[0] - '0');
    *minor = (unsigned)strtoul(text + 2, &end, 10);

    // n.n is n.n0, as MS-DOS took 5.0 for 5.00.
    if(end - (text + 2) == 1) *minor *= 10;

    return !*end && end - (text + 2) <= 2 && (*major > 2 || (*major == 2 && *minor >= 11));
}

static void list(void)
{
    if(!count)
    {
        printf("The version table is empty.\n");
        return;
    }

    for(unsigned i = 0; i < count; i++) printf("%-13s %u.%02u\n", table[i].name, table[i].major, table[i].minor);
}

int main(int argc, char **argv)
{
    const char *names[2] = {NULL, NULL};
    int         given    = 0;
    bool delete = false, quiet = false;

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(a[0] == '/')
        {
            if(!strcmp(a, "/?"))
            {
                usage();
                return EXIT_OK;
            }
            else if(!dos64_stricmp(a, "/DELETE") || !dos64_stricmp(a, "/D"))
                delete = true;
            else if(!dos64_stricmp(a, "/QUIET") || !dos64_stricmp(a, "/Q"))
                quiet = true;
            else
            {
                printf("Invalid switch - %s\n", a);
                return EXIT_SWITCH;
            }

            continue;
        }

        // drive:path, where MS-DOS's SETVER.EXE was: accepted before the file name.
        if(given == 0 && isalpha((unsigned char)a[0]) && a[1] == ':' && (!a[2] || strchr(a, '\\')) &&
           !strchr(a + 2, '.'))
            continue;

        if(given == 2)
        {
            printf("Too many command line parameters\n");
            return EXIT_TOO_MANY;
        }

        names[given++] = a;
    }

    if(quiet && !delete)
    {
        printf("Invalid switch - /QUIET, only with /DELETE\n");
        return EXIT_SWITCH;
    }

    locate_table();

    if(!read_table())
    {
        printf("Unable to read the version table %s\n", table_path);
        return EXIT_READ;
    }

    if(!given && !delete)
    {
        list();
        return EXIT_OK;
    }

    char name[13];

    if(!given)
    {
        printf("Missing parameter: the file name\n");
        return EXIT_MISSING;
    }

    if(!file_name(names[0], name))
    {
        printf("Invalid filename - %s\n", names[0]);
        return EXIT_FILENAME;
    }

    int at = find(name);

    if(delete)
    {
        if(given > 1)
        {
            printf("Too many command line parameters\n");
            return EXIT_TOO_MANY;
        }

        if(at < 0)
        {
            printf("Specified entry was not found in the version table\n");
            return EXIT_NOT_FOUND;
        }

        memmove(&table[at], &table[at + 1], (count - (unsigned)at - 1) * sizeof(entry));
        count--;
    }
    else
    {
        unsigned major, minor;

        if(given < 2)
        {
            printf("Missing parameter: the version, n.nn\n");
            return EXIT_MISSING;
        }

        if(!parse_version(names[1], &major, &minor))
        {
            printf("Invalid version number, format must be 2.11 - 9.99\n");
            return EXIT_VERSION;
        }

        if(at < 0)
        {
            if(count == ENTRIES)
            {
                printf("The version table is full\n");
                return EXIT_TABLE_FULL;
            }

            at = (int)count++;
            snprintf(table[at].name, sizeof(table[at].name), "%s", name);
        }

        table[at].major = major;
        table[at].minor = minor;
    }

    if(!write_table())
    {
        printf("Unable to write the version table %s\n", table_path);
        return EXIT_WRITE;
    }

    if(!quiet) printf("Version table successfully updated\nThe change takes effect the next time %s starts\n", name);

    return EXIT_OK;
}