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
 * @file dirs.c
 * @brief Checks the directory and name syscalls on C:; the exit code has a bit set for each check that fails.
 *
 * It makes C:\\TESTS\\Sub Dir, works in it and removes it again.
 */

#include "dos64.h"

#define DIR "C:\\TESTS\\Sub Dir"

static int touch(const char *path)
{
    int64_t h = DOS64_CALL2(DOS64_SYS_CREATE, path, 0);

    return h >= 0 && DOS64_CALL1(DOS64_SYS_CLOSE, h) == 0;
}

/** Counts the matches of a search; with @p wanted, tells whether that name is one of them. */
static int count(const char *pattern, int attributes, const char *wanted, int *found)
{
    dos64_find_data data;
    int             n      = 0;
    int64_t         handle = DOS64_CALL3(DOS64_SYS_FIND_FIRST, pattern, attributes, &data);

    if(found) *found = 0;

    if(handle < 0) return handle == -DOS64_E_FILE_NOT_FOUND ? 0 : -1;

    do
    {
        n++;

        if(wanted && found && !test_strcmp(data.name, wanted)) *found = 1;
    } while(DOS64_CALL2(DOS64_SYS_FIND_NEXT, handle, &data) == 0);

    DOS64_CALL1(DOS64_SYS_FIND_CLOSE, handle);

    return n;
}

int main(dos64_pib *pib)
{
    int  failed = 0, found;
    char buffer[300];

    (void)pib;

    if(DOS64_CALL1(DOS64_SYS_MKDIR, DIR) != 0) return 1;
    if(DOS64_CALL1(DOS64_SYS_MKDIR, DIR) != -DOS64_E_ACCESS_DENIED) failed |= 1 << 1;

    if(!touch(DIR "\\a.txt") || !touch(DIR "\\Long Name File.txt") || !touch(DIR "\\b.dat") ||
       !touch(DIR "\\hidden.txt"))
        failed |= 1 << 2;
    if(DOS64_CALL2(DOS64_SYS_SET_ATTRIBUTES, DIR "\\hidden.txt", DOS64_ATTR_HIDDEN) != 0) failed |= 1 << 3;

    // Searches: attributes, wildcards, short names, "." and "..".
    if(count(DIR "\\*.txt", 0, "Long Name File.txt", &found) != 2 || !found) failed |= 1 << 4;
    if(count(DIR "\\*.txt", DOS64_ATTR_HIDDEN, "hidden.txt", &found) != 3 || !found) failed |= 1 << 5;
    if(count(DIR "\\*.*", DOS64_ATTR_HIDDEN | DOS64_ATTR_DIRECTORY, "..", &found) != 6 || !found) failed |= 1 << 6;
    if(count(DIR "\\LONGNA~1.TXT", 0, "Long Name File.txt", &found) != 1 || !found) failed |= 1 << 7;
    if(count(DIR "\\*.xyz", 0, NULL, NULL) != 0) failed |= 1 << 8;
    if(count("C:\\NODIR\\*.*", 0, NULL, NULL) != -1) failed |= 1 << 9;

    // Current directory.
    if(DOS64_CALL1(DOS64_SYS_CHDIR, DIR) != 0) failed |= 1 << 10;
    if(DOS64_CALL3(DOS64_SYS_GETCWD, 0, buffer, sizeof(buffer)) < 0 || test_strcmp(buffer, DIR)) failed |= 1 << 11;
    if(!touch("rel.txt") || DOS64_CALL1(DOS64_SYS_GET_ATTRIBUTES, DIR "\\REL.TXT") < 0) failed |= 1 << 12;
    if(DOS64_CALL1(DOS64_SYS_RMDIR, DIR) != -DOS64_E_CURRENT_DIRECTORY) failed |= 1 << 13;
    if(DOS64_CALL1(DOS64_SYS_CHDIR, "..") != 0) failed |= 1 << 14;

    // Renaming, attributes, information and times.
    if(DOS64_CALL2(DOS64_SYS_RENAME, DIR "\\a.txt", DIR "\\renamed.txt") != 0) failed |= 1 << 15;
    if(DOS64_CALL1(DOS64_SYS_GET_ATTRIBUTES, DIR "\\a.txt") != -DOS64_E_FILE_NOT_FOUND) failed |= 1 << 16;
    if(DOS64_CALL1(DOS64_SYS_GET_ATTRIBUTES, DIR "\\renamed.txt") != DOS64_ATTR_ARCHIVE) failed |= 1 << 17;

    dos64_time      when = {1999, 12, 31, 23, 59, 58, 0};
    dos64_file_info info;

    if(DOS64_CALL4(DOS64_SYS_SET_TIMES, DIR "\\renamed.txt", 0, &when, 0) != 0 ||
       DOS64_CALL2(DOS64_SYS_GET_INFO, DIR "\\renamed.txt", &info) != 0 || info.modified.year != 1999 ||
       info.drive != 2)
        failed |= 1 << 18;

    // True names.
    if(DOS64_CALL3(DOS64_SYS_TRUENAME, "c:\\tests\\sub dir\\RENAMED.TXT", buffer, sizeof(buffer)) < 0 ||
       test_strcmp(buffer, DIR "\\renamed.txt"))
        failed |= 1 << 19;
    if(DOS64_CALL3(DOS64_SYS_SHORT_NAME, DIR "\\renamed.txt", buffer, sizeof(buffer)) < 0 ||
       test_strcmp(buffer, "C:\\TESTS\\SUBDIR~1\\RENAMED.TXT"))
    {
        failed |= 1 << 20;
        test_write(DOS64_STDAUX, "DIRS.EXE: short name ");
        test_write(DOS64_STDAUX, buffer);
        test_write(DOS64_STDAUX, "\r\n");
    }
    if(DOS64_CALL3(DOS64_SYS_TRUENAME, "C:\\TESTS\\NUL.TXT", buffer, sizeof(buffer)) < 0 || test_strcmp(buffer, "NUL"))
        failed |= 1 << 21;

    // Names matched as a find matches them, with DOS's wildcards.
    if(DOS64_CALL2(DOS64_SYS_MATCH_NAME, "*.txt", "Long Name File.TXT") != 1 ||
       DOS64_CALL2(DOS64_SYS_MATCH_NAME, "r?named.*", "RENAMED.TXT") != 1 ||
       DOS64_CALL2(DOS64_SYS_MATCH_NAME, "*.*", "NOEXT") != 1 ||
       DOS64_CALL2(DOS64_SYS_MATCH_NAME, "*.", "NOEXT") != 1 || DOS64_CALL2(DOS64_SYS_MATCH_NAME, "*.", "A.TXT") != 0 ||
       DOS64_CALL2(DOS64_SYS_MATCH_NAME, "*.dat", "a.txt") != 0)
        failed |= 1 << 30;

    // Deleting: read-only files stay, hidden ones are not touched by wildcards.
    if(DOS64_CALL2(DOS64_SYS_SET_ATTRIBUTES, DIR "\\b.dat", DOS64_ATTR_READ_ONLY) != 0) failed |= 1 << 22;
    if(DOS64_CALL1(DOS64_SYS_DELETE, DIR "\\*.dat") != -DOS64_E_ACCESS_DENIED) failed |= 1 << 23;
    if(DOS64_CALL2(DOS64_SYS_SET_ATTRIBUTES, DIR "\\b.dat", 0) != 0 ||
       DOS64_CALL1(DOS64_SYS_DELETE, DIR "\\*.dat") != 1)
        failed |= 1 << 24;
    if(DOS64_CALL1(DOS64_SYS_RMDIR, DIR) != -DOS64_E_DIRECTORY_NOT_EMPTY) failed |= 1 << 25;
    if(DOS64_CALL1(DOS64_SYS_DELETE, DIR "\\*.*") != 3) failed |= 1 << 26;
    if(DOS64_CALL2(DOS64_SYS_SET_ATTRIBUTES, DIR "\\hidden.txt", 0) != 0 ||
       DOS64_CALL1(DOS64_SYS_DELETE, DIR "\\hidden.txt") != 1)
        failed |= 1 << 27;
    if(DOS64_CALL1(DOS64_SYS_RMDIR, DIR) != 0) failed |= 1 << 28;

    // A search left open is closed by the kernel when the program ends.
    dos64_find_data data;

    if(DOS64_CALL3(DOS64_SYS_FIND_FIRST, "C:\\TESTS\\*.EXE", 0, &data) < 0) failed |= 1 << 29;

    return test_report("DIRS.EXE", failed);
}