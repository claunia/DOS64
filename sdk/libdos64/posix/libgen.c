// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file libgen.c
 * @brief basename() and dirname() for DOS paths: "C:", "C:\" and "\" keep their drive and root.
 */

#include <libgen.h>
#include <stdbool.h>
#include <string.h>

static bool separator(char c) { return c == '/' || c == '\\'; }

/** Bytes of the drive, "C:", at the start of @p path, or 0. */
static size_t drive_length(const char *path) { return path[0] && path[1] == ':' ? 2 : 0; }

char *basename(char *path)
{
    static char dot[] = ".";

    if(!path || !*path) return dot;

    size_t start = drive_length(path), end = strlen(path);

    // Separators at the end do not count; a root keeps one.
    while(end > start + 1 && separator(path[end - 1])) end--;

    if(end == start) return dot;
    if(end == start + 1 && separator(path[start]))
    {
        path[start + 1] = '\0';
        return path + start;
    }

    path[end] = '\0';

    size_t from = end;

    while(from > start && !separator(path[from - 1])) from--;

    return path + from;
}

char *dirname(char *path)
{
    static char dot[] = ".";

    if(!path || !*path) return dot;

    size_t start = drive_length(path), end = strlen(path);

    while(end > start + 1 && separator(path[end - 1])) end--;  // Trailing separators.
    while(end > start && !separator(path[end - 1])) end--;     // The last name.
    while(end > start + 1 && separator(path[end - 1])) end--;  // The separators before it.

    if(end == start)
    {
        if(!start) return dot;

        path[start] = '\0';  // "C:name" is in "C:".
        return path;
    }

    path[end] = '\0';
    return path;
}