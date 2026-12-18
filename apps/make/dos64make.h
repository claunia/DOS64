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
 * @file dos64make.h
 * @brief DOS64's layer of GNU make: what its POSIX and Windows layers do, on DOS64's API.
 *
 * GNU make's DOS64 port (D117) keeps POSIX out, as the SDK does: what make takes from POSIX elsewhere, a file's
 * status, directories, running commands and temporary files, it takes here from DOS64's API. DOS64's EXEC runs a
 * program to its end, so make runs one command at a time, as on DJGPP.
 */

#ifndef DOS64_MAKE_H
#define DOS64_MAKE_H

#include <dos64/dos64.h>
#include <dos64/stdio.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

/* The types GNU make takes from POSIX, for its own variables. A process is the number make gives it. */
typedef int       pid_t;
typedef ptrdiff_t ssize_t;

#define alloca __builtin_alloca

/** What make asks of a file, where POSIX's stat() tells it elsewhere. */
typedef struct
{
    int    directory; /**< 1 for a directory. */
    time_t modified;  /**< When it was last written, as time() counts. */
} dos64_make_status;

/**
 * Fills @p status for @p name, a file or a directory; returns 0, or -1 with errno set. A name ending in a separator,
 * or in "\.", names a directory: a file so named gives ENOTDIR, as POSIX's stat() does.
 */
int dos64_make_get_status(const char *name, dos64_make_status *status);

/** The full, canonical path of @p name, in memory from xmalloc(); @p name itself when it has none. */
char *dos64_make_full_path(const char *name);

/** Changes the current drive and directory to @p path; 0, or -1 with errno set. */
int dos64_make_chdir(const char *path);

/** The current directory, as "C:\\DIR", in @p buffer of @p size bytes: @p buffer, or NULL with errno set. */
char *dos64_make_getcwd(char *buffer, size_t size);

/** A directory being read. */
typedef struct dos64_make_directory dos64_make_directory;

/** Starts reading the directory @p name; NULL when it cannot be read. */
dos64_make_directory *dos64_make_open_directory(const char *name);

/** The next name in @p directory, without "." and "..": valid until the next call; NULL after the last. */
const char *dos64_make_read_directory(dos64_make_directory *directory);

void dos64_make_close_directory(dos64_make_directory *directory);

/**
 * The names @p pattern matches, '*' and '?' matching as DIR's wildcards do in any of its parts: in *@p names, an
 * array of strings from xmalloc() ended by NULL, sorted. Returns how many; with none, *@p names is NULL.
 */
size_t dos64_make_glob(const char *pattern, char ***names);

void dos64_make_glob_free(char **names);

/** The program @p name, an .EXE or .COM file, found as COMMAND.COM finds it, in memory from xmalloc(); or NULL. */
char *dos64_make_find_program(const char *name);

/**
 * Runs the program argv[0], found as dos64_make_find_program() finds it, with the arguments that follow and the
 * environment @p environment. With @p out not -1, the program's standard output goes to that handle. Returns the
 * program's status as POSIX's wait() gives it, its code in bits 8 to 15 and a signal in bits 0 to 6: SIGINT when
 * Ctrl-C ended it, SIGSEGV when an exception did. Returns -1 with errno set when it could not run.
 */
int dos64_make_run(char *const *argv, char *const *environment, int out);

/** Runs @p line with the DOS shell @p shell, as "shell /C line"; as dos64_make_run() does. */
int dos64_make_run_shell(const char *shell, const char *line, char *const *environment, int out);

/** Creates the file @p name, a template whose last six characters are X's, made unique; a handle, or -1. */
int dos64_make_create_temporary(char *name);

/** Sets the modification time of @p name to now, creating it when it does not exist; 0, or -1 with errno set. */
int dos64_make_touch(const char *name);

/** Takes Ctrl-C from now on: it stops make at its next command (dos64_make_break_pressed()). */
void dos64_make_catch_break(void);

/** 1 when Ctrl-C was pressed while make itself ran. */
int dos64_make_break_pressed(void);

#endif