// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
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
 * @file physfstest.c
 * @brief Checks PhysicsFS on DOS64: PHYSFSTEST archive...
 *
 * Writes, reads, lists and deletes files in the current directory, then mounts each archive given, which holds
 * HELLO.TXT with "Hello from an archive\n" and sub/numbers.bin with the bytes 0 to 255, and reads both from two
 * threads. The CD directories it finds are listed.
 */

#include <physfs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <threads.h>
#include <time.h>

static int failures;

static void check(int passed, const char *what)
{
    if(passed) return;

    printf("physfstest: %s failed: %s\n", what, PHYSFS_getErrorByCode(PHYSFS_getLastErrorCode()));
    failures++;
}

static int holds(const char *name, const void *expected, size_t length)
{
    char         buffer[512];
    PHYSFS_File *file = PHYSFS_openRead(name);
    int          same;

    if(!file) return 0;

    same = PHYSFS_fileLength(file) == (PHYSFS_sint64)length &&
           PHYSFS_readBytes(file, buffer, sizeof(buffer)) == (PHYSFS_sint64)length &&
           memcmp(buffer, expected, length) == 0;
    PHYSFS_close(file);
    return same;
}

static int count(const char *directory)
{
    char **names = PHYSFS_enumerateFiles(directory);
    int    found = 0;

    while(names && names[found]) found++;

    PHYSFS_freeList(names);
    return found;
}

static void check_directories(const char *program)
{
    const char *base = PHYSFS_getBaseDir();
    const char *preferences;
    size_t      length = base ? strlen(base) : 0;

    check(strcmp(PHYSFS_getDirSeparator(), "\\") == 0, "the separator");
    check(length && base[length - 1] == '\\' && strncmp(base, program, length) == 0, "the base directory");
    preferences = PHYSFS_getPrefDir("DOS64", "PhysFSTest");
    check(preferences && strncmp(preferences, base, length) == 0 &&
              strcmp(preferences + length, "DOS64\\PhysFSTest\\") == 0,
          "the directory of preferences");
    check(preferences && PHYSFS_mount(preferences, "/preferences", 1), "which is there");
}

static void check_writing(void)
{
    PHYSFS_File *file;
    PHYSFS_Stat  status;

    check(PHYSFS_setWriteDir("."), "setting the write directory");
    check(PHYSFS_mkdir("PFS/sub"), "making a directory");
    file = PHYSFS_openWrite("PFS/sub/A long name.text");
    check(file && PHYSFS_writeBytes(file, "one,", 4) == 4 && PHYSFS_close(file), "writing");
    file = PHYSFS_openAppend("PFS/sub/A long name.text");
    check(file && PHYSFS_tell(file) == 4 && PHYSFS_writeBytes(file, "two", 3) == 3 && PHYSFS_flush(file) &&
              PHYSFS_close(file),
          "appending");
    file = PHYSFS_openWrite("PFS/NOEXT");
    check(file && PHYSFS_close(file), "an empty file");

    check(PHYSFS_mount(".\\", NULL, 1), "mounting the current directory");
    check(holds("PFS/sub/A long name.text", "one,two", 7), "reading it back");
    check(holds("pfs/SUB/a LONG name.TEXT", "one,two", 7), "reading it by a name in another case");
    check(count("PFS") == 2 && count("PFS/sub") == 1, "listing");
    check(PHYSFS_stat("PFS/sub", &status) && status.filetype == PHYSFS_FILETYPE_DIRECTORY, "a directory's type");
    check(PHYSFS_stat("PFS/sub/A long name.text", &status) && status.filetype == PHYSFS_FILETYPE_REGULAR &&
              status.filesize == 7 && llabs((long long)(status.modtime - time(NULL))) < 300,
          "a file's type, size and time");
    check(!PHYSFS_exists("PFS/missing") && !PHYSFS_openRead("PFS/missing") &&
              PHYSFS_getLastErrorCode() == PHYSFS_ERR_NOT_FOUND,
          "a missing file");

    /* DOS64's calls take wildcards: PhysicsFS's names do not. */
    check(!PHYSFS_delete("PFS/sub/*") && !PHYSFS_delete("PFS/NOEX?"), "refusing to delete by a wildcard");
    check(!PHYSFS_openRead("PFS/NOEX*") && !PHYSFS_exists("PFS/*"), "and to open by one");
    check(PHYSFS_exists("PFS/sub/A long name.text") && PHYSFS_exists("PFS/NOEXT"), "which keeps the files");

    check(!PHYSFS_delete("PFS/sub"), "refusing to delete a directory that is not empty");
    check(PHYSFS_delete("PFS/sub/A long name.text") && PHYSFS_delete("PFS/sub") && PHYSFS_delete("PFS/NOEXT") &&
              PHYSFS_delete("PFS") && !PHYSFS_exists("PFS"),
          "deleting");
    check(PHYSFS_unmount(".\\"), "unmounting");
}

static int read_often(void *argument)
{
    const char   *mounted = argument;
    unsigned char numbers[256];
    char          name[64];
    int           round, i, wrong = 0;

    for(i = 0; i < 256; i++) numbers[i] = (unsigned char)i;

    snprintf(name, sizeof(name), "%s/sub/numbers.bin", mounted);

    for(round = 0; round < 20; round++)
    {
        wrong += !holds(name, numbers, sizeof(numbers));
        thrd_yield();
    }

    return wrong;
}

static void check_archive(const char *archive, int number)
{
    static const char hello[] = "Hello from an archive\n";
    char              mounted[32], name[64];
    thrd_t            threads[2];
    int               wrong[2] = {-1, -1}, i;

    snprintf(mounted, sizeof(mounted), "/archive%d", number);

    if(!PHYSFS_mount(archive, mounted, 1))
    {
        check(0, archive);
        return;
    }

    snprintf(name, sizeof(name), "%s/HELLO.TXT", mounted);
    check(holds(name, hello, strlen(hello)), archive);

    for(i = 0; i < 2; i++) check(thrd_create(&threads[i], read_often, mounted) == thrd_success, "starting a thread");

    for(i = 0; i < 2; i++) thrd_join(threads[i], &wrong[i]);

    check(wrong[0] == 0 && wrong[1] == 0, "reading on two threads");
    printf("physfstest: read %s\n", archive);
}

int main(int argc, char *argv[])
{
    char **drives;
    int    i;

    if(!PHYSFS_init(argv[0]))
    {
        check(0, "PHYSFS_init");
        return 1;
    }

    check_directories(argv[0]);
    check_writing();

    for(i = 1; i < argc; i++) check_archive(argv[i], i);

    drives = PHYSFS_getCdRomDirs();

    for(i = 0; drives && drives[i]; i++) printf("physfstest: CD in %s\n", drives[i]);

    PHYSFS_freeList(drives);
    check(PHYSFS_deinit(), "PHYSFS_deinit");

    if(failures) return 1;

    printf("physfstest: ok\n");
    return 0;
}