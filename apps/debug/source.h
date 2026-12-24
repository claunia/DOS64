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
 * @file source.h
 * @brief DEBUG's source-level commands (D379): the images of the debugged program with their debugging information,
 * symbols for addresses in the single-letter commands, and the dot commands.
 *
 * The images are the program and, once the kernel lists them, its DLLs, each with the difference between where it was
 * linked and where it was loaded. Commands write to a stream, so the tests read what they print.
 */

#ifndef DOS64_DEBUG_SOURCE_H
#define DOS64_DEBUG_SOURCE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "dbgfind.h"
#include "dbginfo.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define SRC_MAX_IMAGES 64
#define SRC_PATH_SIZE  260

    typedef struct
    {
        char      path[SRC_PATH_SIZE];
        char      used[SRC_PATH_SIZE];  ///< The file the debugging information came from.
        dbg_found found;
        dbg_info  info;
        uint64_t  base;  ///< Where it was loaded.
        uint64_t  size;
        uint64_t  bias;  ///< Added to the model's addresses: where it was loaded less where it was linked.
    } src_image;

    typedef struct
    {
        src_image   images[SRC_MAX_IMAGES];
        size_t      count;
        const char *tree;    ///< The symbol tree, \DOS64\SYMBOLS beside DEBUG, or NULL.
        const char *search;  ///< DBGPATH's directories, or NULL.
    } src_session;

    /** Adds the image at @p path loaded at @p base, with its debugging information. False when it cannot be read. */
    bool src_add_image(src_session *session, const char *path, uint64_t base);

    /** Adds the program at @p path, which waits at its entry, @p entry: its base is found from it. */
    bool src_add_program(src_session *session, const char *path, uint64_t entry);

    /** Forgets every image. */
    void src_clear(src_session *session);

    /** The image holding @p address, or NULL. */
    const src_image *src_image_at(const src_session *session, uint64_t address);

    /**
     * The address of the @p length characters at @p text: where a function's body starts, after its prologue, as a
     * breakpoint on it stops, so that its arguments are in place; a variable's address or an export, by name; or a
     * line's first address, as file:line. False when nothing has that name.
     */
    bool src_resolve(const src_session *session, const char *text, size_t length, uint64_t *address);

    /** As src_resolve(), but a function's first instruction, before its prologue: where U unassembles it from. */
    bool src_resolve_entry(const src_session *session, const char *text, size_t length, uint64_t *address);

    /** Writes @p address as name+offset into @p out, of @p size bytes; false when no symbol holds it. */
    bool src_symbolize(const src_session *session, uint64_t address, char *out, size_t size);

    /**
     * Runs the dot command @p line (".LINE", ".SYM", ".DLL"), writing to @p out. False when it is no such command or
     * its parameters are wrong, which DEBUG marks as its other commands' errors.
     */
    bool src_command(src_session *session, const char *line, FILE *out);

#ifdef __cplusplus
}
#endif

#endif