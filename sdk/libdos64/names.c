// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file names.c
 * @brief Names and paths without a syscall: case-insensitive comparison, and splitting and joining paths (D111).
 *
 * What programs took from POSIX's strings.h and libgen.h, in DOS's style: comparisons that ignore the case of ASCII
 * letters, as DOS's names do, and a path's drive, directory, name and extension, as DOS compilers' fnsplit() and
 * _splitpath() gave them.
 */

#include <dos64/dos64.h>

#include <string.h>

static int upper(int c) { return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c; }

int dos64_strnicmp(const char *a, const char *b, size_t count)
{
    for(size_t i = 0; i < count; i++)
    {
        const int x = upper((unsigned char)a[i]), y = upper((unsigned char)b[i]);

        if(x != y || !x) return x - y;
    }

    return 0;
}

int dos64_stricmp(const char *a, const char *b) { return dos64_strnicmp(a, b, (size_t)-1); }

/** Copies @p length bytes of @p from into @p to, of @p size bytes, cut short to fit, and ends it. */
static void copy_part(char *to, size_t size, const char *from, size_t length)
{
    if(length >= size) length = size - 1;

    memcpy(to, from, length);
    to[length] = '\0';
}

static int is_separator(char c) { return c == '\\' || c == '/'; }

dos64_path_parts *dos64_split_path(const char *path, dos64_path_parts *parts)
{
    size_t length = strlen(path), at = 0;

    // The drive: a letter and a colon.
    if(length >= 2 && path[1] == ':' && ((path[0] | 0x20) >= 'a' && (path[0] | 0x20) <= 'z')) at = 2;

    copy_part(parts->drive, sizeof(parts->drive), path, at);

    // The directory: up to the last separator, which it keeps.
    size_t name = length;

    while(name > at && !is_separator(path[name - 1])) name--;

    copy_part(parts->directory, sizeof(parts->directory), path + at, name - at);

    // The extension: the last part's last dot and what follows it, but for "." and "..".
    const char *last      = path + name;
    size_t      last_size = length - name;
    size_t      dot       = last_size;

    if(strcmp(last, ".") != 0 && strcmp(last, "..") != 0)
        while(dot > 0 && last[dot - 1] != '.') dot--;

    if(dot == 0 || strcmp(last, ".") == 0 || strcmp(last, "..") == 0)
        dot = last_size;
    else
        dot--;

    copy_part(parts->name, sizeof(parts->name), last, dot);
    copy_part(parts->extension, sizeof(parts->extension), last + dot, last_size - dot);
    return parts;
}

int64_t dos64_make_path(const dos64_path_parts *parts, char *buffer, size_t size)
{
    char   path[DOS64_DRIVE_MAX + DOS64_DIRECTORY_MAX + 2 * DOS64_NAME_MAX + 3];
    size_t length = 0;

    const size_t drive = strlen(parts->drive), directory = strlen(parts->directory);
    const size_t name = strlen(parts->name), extension = strlen(parts->extension);

    memcpy(path, parts->drive, drive);
    length += drive;

    if(drive == 1) path[length++] = ':';

    memcpy(path + length, parts->directory, directory);
    length += directory;

    if(directory && !is_separator(parts->directory[directory - 1])) path[length++] = '\\';

    memcpy(path + length, parts->name, name);
    length += name;

    if(extension && parts->extension[0] != '.') path[length++] = '.';

    memcpy(path + length, parts->extension, extension);
    length += extension;

    if(length >= size)
    {
        if(size) buffer[0] = '\0';

        return -DOS64_E_BUFFER_TOO_SMALL;
    }

    memcpy(buffer, path, length);
    buffer[length] = '\0';
    return (int64_t)length;
}