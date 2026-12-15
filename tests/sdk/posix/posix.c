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
 * @file posix.c
 * @brief Checks the SDK's POSIX functions: files through descriptors, stat, directories and their streams, and the
 * working directory.
 *
 * Built with the SDK, as a user would build it. It works in C:\\TESTS\\POSIXDIR and reports on AUX: "POSIX.EXE: all
 * passed" or the mask of failed checks, which is also its exit code.
 */

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define DIR_NAME "C:\\TESTS\\POSIXDIR"
#define AUX      3

static void report(int failed)
{
    char line[64];
    int  n = failed ? snprintf(line, sizeof(line), "POSIX.EXE: failed 0x%08x\r\n", failed)
                    : snprintf(line, sizeof(line), "POSIX.EXE: all passed\r\n");

    write(AUX, line, (size_t)n);
}

int main(void)
{
    int         failed = 0;
    char        cwd[260], buffer[64];
    struct stat st;

    // Directories: make one and work in it.
    if(mkdir(DIR_NAME, 0755) != 0 || stat(DIR_NAME, &st) != 0 || !S_ISDIR(st.st_mode)) failed |= 1 << 0;
    if(chdir(DIR_NAME) != 0 || !getcwd(cwd, sizeof(cwd)) || strcmp(cwd, DIR_NAME)) failed |= 1 << 1;

    // A file through descriptors: write, seek, read, stat it.
    int fd = open("data.txt", O_RDWR | O_CREAT | O_TRUNC, 0644);

    if(fd < 0 || write(fd, "hello posix", 11) != 11 || lseek(fd, 6, SEEK_SET) != 6 || read(fd, buffer, 5) != 5 ||
       memcmp(buffer, "posix", 5))
        failed |= 1 << 2;
    if(fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size != 11) failed |= 1 << 3;
    if(ftruncate(fd, 5) != 0 || fstat(fd, &st) != 0 || st.st_size != 5) failed |= 1 << 4;

    // Duplicates share the file and its position.
    int copy = dup(fd);

    if(copy < 0 || lseek(copy, 0, SEEK_SET) != 0 || read(fd, buffer, 5) != 5 || memcmp(buffer, "hello", 5) ||
       close(copy) != 0)
        failed |= 1 << 5;
    if(close(fd) != 0 || close(fd) == 0 || errno != EBADF) failed |= 1 << 6;

    // Existence, read-only files, and a name that is not there.
    if(access("data.txt", F_OK) != 0 || access("nothere.txt", F_OK) == 0 || errno != ENOENT) failed |= 1 << 7;
    if(chmod("data.txt", 0444) != 0 || access("data.txt", W_OK) == 0 || chmod("data.txt", 0644) != 0) failed |= 1 << 8;
    if(open("data.txt", O_RDWR | O_CREAT | O_EXCL, 0644) >= 0 || errno != EEXIST) failed |= 1 << 9;

    // A directory stream sees the file.
    fd = creat("second.txt", 0644);
    close(fd);

    DIR           *dir   = opendir(".");
    struct dirent *entry = NULL;
    int            seen  = 0;

    while(dir && (entry = readdir(dir)))
    {
        if(!strcmp(entry->d_name, "data.txt")) seen |= 1;
        if(!strcmp(entry->d_name, "second.txt")) seen |= 2;
    }

    if(!dir || seen != 3 || closedir(dir) != 0) failed |= 1 << 10;

    // The console is a terminal; a file is not.
    fd = open("data.txt", O_RDONLY);

    if(!isatty(1) || isatty(fd)) failed |= 1 << 11;
    if(fstat(1, &st) != 0 || !S_ISCHR(st.st_mode)) failed |= 1 << 12;

    close(fd);

    // Clean up.
    if(unlink("data.txt") != 0 || unlink("second.txt") != 0 || chdir("C:\\TESTS") != 0 || rmdir(DIR_NAME) != 0 ||
       stat(DIR_NAME, &st) == 0)
        failed |= 1 << 13;

    if(getpid() <= 0) failed |= 1 << 14;

    report(failed);

    return failed;
}