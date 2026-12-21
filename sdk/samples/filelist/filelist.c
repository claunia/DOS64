// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file filelist.c
 * @brief A directory listed with DOS64's find calls: each file's long and short names, size, attributes and time,
 * sorted by name, and with /S the directories below it too.
 *
 * FILELIST [directory] [/S]
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

/** What is kept of each file found, to sort them before they are shown. */
typedef struct
{
    dos64_find_data data;
} entry;

static int by_name(const void *a, const void *b)
{
    const entry *x = a, *y = b;
    int          xd = (x->data.info.attributes & DOS64_ATTR_DIRECTORY) != 0;
    int          yd = (y->data.info.attributes & DOS64_ATTR_DIRECTORY) != 0;

    // Directories first, then names without regard to case, as DOS compares them.
    if(xd != yd) return yd - xd;

    return dos64_stricmp(x->data.name, y->data.name);
}

static uint64_t files, bytes;

static void list(const char *directory, int recurse)
{
    char    pattern[DOS64_DIRECTORY_MAX + 4];
    entry  *entries = NULL;
    size_t  count = 0, room = 0;
    int64_t search;

    snprintf(pattern, sizeof(pattern), "%s\\*.*", directory);

    // A search finds the ordinary files, and the hidden and system ones and the directories when they are asked for.
    // dos64_find_close() ends it, freeing its handle.
    dos64_find_data data;
    const unsigned  all = DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_DIRECTORY;

    for(search = dos64_find_first(pattern, all, &data); search >= 0;)
    {
        if(strcmp(data.name, ".") && strcmp(data.name, ".."))
        {
            if(count == room)
            {
                room    = room ? room * 2 : 32;
                entries = realloc(entries, room * sizeof(entry));
            }

            entries[count++].data = data;
        }

        if(dos64_find_next(search, &data) < 0) break;
    }

    if(search >= 0) dos64_find_close(search);

    qsort(entries, count, sizeof(entry), by_name);
    printf("\n Directory of %s\n\n", directory);

    for(size_t i = 0; i < count; i++)
    {
        const dos64_file_info *info = &entries[i].data.info;
        char                   attributes[6];

        attributes[0] = info->attributes & DOS64_ATTR_READ_ONLY ? 'R' : '-';
        attributes[1] = info->attributes & DOS64_ATTR_HIDDEN ? 'H' : '-';
        attributes[2] = info->attributes & DOS64_ATTR_SYSTEM ? 'S' : '-';
        attributes[3] = info->attributes & DOS64_ATTR_ARCHIVE ? 'A' : '-';
        attributes[4] = 0;

        // The short name is the 8.3 alias a long name has on FAT; it is empty where the file system has none.
        printf("%-12s ", entries[i].data.short_name);

        if(info->attributes & DOS64_ATTR_DIRECTORY)
            printf("%14s", "<DIR>");
        else
            printf("%14llu", (unsigned long long)info->size);

        printf(" %s %04u-%02u-%02u %02u:%02u  %s\n", attributes, info->modified.year, info->modified.month,
               info->modified.day, info->modified.hour, info->modified.minute, entries[i].data.name);

        if(!(info->attributes & DOS64_ATTR_DIRECTORY))
        {
            files++;
            bytes += info->size;
        }
    }

    // The directories below, each listed after this one.
    for(size_t i = 0; recurse && i < count; i++)
    {
        if(!(entries[i].data.info.attributes & DOS64_ATTR_DIRECTORY)) continue;

        char below[DOS64_DIRECTORY_MAX + 4];

        snprintf(below, sizeof(below), "%s\\%s", directory, entries[i].data.name);
        list(below, recurse);
    }

    free(entries);
}

int main(int argc, char **argv)
{
    const char *directory = ".";
    int         recurse   = 0;

    for(int i = 1; i < argc; i++)
    {
        if(!dos64_stricmp(argv[i], "/S"))
            recurse = 1;
        else
            directory = argv[i];
    }

    // The full name of the directory, as DOS's TRUENAME gives it, from what was typed.
    char full[DOS64_DIRECTORY_MAX];

    if(dos64_truename(directory, full, sizeof(full)) < 0)
    {
        printf("No such directory: %s\n", directory);
        return 1;
    }

    // The root's name already ends with its backslash.
    size_t length = strlen(full);

    if(length > 0 && full[length - 1] == '\\') full[length - 1] = 0;

    list(full, recurse);
    printf("\n%llu files, %llu bytes\n", (unsigned long long)files, (unsigned long long)bytes);

    return 0;
}