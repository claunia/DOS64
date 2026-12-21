// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file fileio.c
 * @brief A file's life with DOS64's handle calls: made in a directory with a long name, written, read, sought,
 * truncated, a range of it locked, its attributes and times changed, renamed and deleted, with its short name and its
 * full name shown.
 *
 * FILEIO works in a directory it makes in the current one, and takes it away at the end.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>

#define DIRECTORY "File I-O sample"
#define FILE_NAME DIRECTORY "\\A file with a long name.txt"
#define NEW_NAME  DIRECTORY "\\Renamed.txt"

/** Shows what a call gave, and stops the program when it failed. */
static int64_t check(const char *what, int64_t result)
{
    if(result < 0)
    {
        printf("%s failed: error %lld\n", what, (long long)-result);
        dos64_exit(1);
    }

    return result;
}

static void show_info(const char *path)
{
    dos64_file_info info;

    check("dos64_get_info", dos64_get_info(path, &info));
    printf("  %llu bytes, attributes %02X, written %04u-%02u-%02u %02u:%02u:%02u\n", (unsigned long long)info.size,
           info.attributes, info.modified.year, info.modified.month, info.modified.day, info.modified.hour,
           info.modified.minute, info.modified.second);
}

int main(void)
{
    char name[DOS64_DIRECTORY_MAX];

    // Long names, with spaces, work everywhere: FAT keeps an 8.3 alias of each beside it.
    check("dos64_mkdir", dos64_mkdir(DIRECTORY));

    int64_t file = check("dos64_create", dos64_create(FILE_NAME, 0));

    check("dos64_truename", dos64_truename(FILE_NAME, name, sizeof(name)));
    printf("Made %s\n", name);

    if(dos64_short_name(FILE_NAME, name, sizeof(name)) >= 0) printf("Its short name is %s\n", name);

    // Writing moves the position on; seeking moves it anywhere, from the start, from where it is or from the end.
    static const char text[] = "The quick brown fox jumps over the lazy dog.\r\n";

    for(int i = 0; i < 3; i++) check("dos64_write", dos64_write(file, text, sizeof(text) - 1));

    int64_t end = check("dos64_seek", dos64_seek(file, 0, DOS64_SEEK_END));

    printf("Wrote 3 lines: the file is %lld bytes\n", (long long)end);

    char word[6] = {0};

    check("dos64_seek", dos64_seek(file, 16, DOS64_SEEK_SET));
    check("dos64_read", dos64_read(file, word, 5));
    printf("The 5 bytes at 16 are \"%s\"\n", word);

    // Locking a range keeps other programs, and the program's children, from it until it is unlocked.
    check("dos64_lock", dos64_lock(file, 0, 10, DOS64_LOCK_RANGE));
    printf("Locked its first 10 bytes, ");
    check("dos64_lock", dos64_lock(file, 0, 10, DOS64_UNLOCK_RANGE));
    printf("and unlocked them\n");

    // Truncating sets the size to the position: the first line is kept.
    check("dos64_seek", dos64_seek(file, (int64_t)sizeof(text) - 1, DOS64_SEEK_SET));
    check("dos64_truncate", dos64_truncate(file));
    check("dos64_close", dos64_close(file));
    printf("Truncated to one line:\n");
    show_info(FILE_NAME);

    // Its time and attributes.
    dos64_time time = {1995, 8, 24, 12, 0, 0, 0};

    check("dos64_set_times", dos64_set_times(FILE_NAME, NULL, &time, NULL));
    check("dos64_set_attributes", dos64_set_attributes(FILE_NAME, DOS64_ATTR_READ_ONLY | DOS64_ATTR_ARCHIVE));
    printf("Dated 1995-08-24 12:00 and made read-only:\n");
    show_info(FILE_NAME);

    // A read-only file cannot be deleted until its attribute is cleared.
    int64_t refused = dos64_delete(FILE_NAME);

    printf("Deleting it now gives error %lld, access denied\n", (long long)-refused);
    check("dos64_set_attributes", dos64_set_attributes(FILE_NAME, DOS64_ATTR_ARCHIVE));
    check("dos64_rename", dos64_rename(FILE_NAME, NEW_NAME));
    printf("Renamed it to Renamed.txt, which reads:\n  ");

    file = check("dos64_open", dos64_open(NEW_NAME, DOS64_OPEN_READ, 0));

    char    line[64];
    int64_t length = check("dos64_read", dos64_read(file, line, sizeof(line) - 1));

    line[length] = 0;
    fputs(line, stdout);
    dos64_close(file);

    check("dos64_delete", dos64_delete(NEW_NAME));
    check("dos64_rmdir", dos64_rmdir(DIRECTORY));
    printf("Deleted it, and its directory\n");

    return 0;
}