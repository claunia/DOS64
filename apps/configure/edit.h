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
 * @file edit.h
 * @brief CONFIGURE's edits of CONFIG.SYS and AUTOEXEC.BAT: one directive or command set, added or removed, every
 * other line kept as it was.
 *
 * Makes no system call, so that the host's unit tests check it. CONFIG.SYS's directives are looked for in its common
 * part: the lines before its first block, [name], and those of its [COMMON] blocks; one that is not there is added
 * at the end of that part. AUTOEXEC.BAT's commands are found by the program they run, however it is written.
 */

#ifndef DOS64_CONFIGURE_EDIT_H
#define DOS64_CONFIGURE_EDIT_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** A text file's lines, without their ends, and whether they ended with CR LF. */
    typedef struct
    {
        char **lines;
        size_t count, capacity;
        bool   crlf;
    } config_text;

    /** Splits @p length bytes into lines; an empty text has none. False when memory ran out. */
    bool config_text_read(config_text *text, const char *data, size_t length);

    /** The lines joined again, each ended as they were, CR LF for a text that had none: malloc()'s, or NULL. */
    char *config_text_write(const config_text *text, size_t *length);

    void config_text_free(config_text *text);

    /** The line of CONFIG.SYS's common part that sets @p name, NAME=value or NAME?=value, or -1. */
    long config_find_directive(const config_text *text, const char *name);

    /** The value @p name is set to, trimmed, in @p value: false when the common part does not set it. */
    bool config_directive_value(const config_text *text, const char *name, char *value, size_t size);

    /** Sets NAME=value, on the line that sets it already, or a new one at the end of the common part. */
    bool config_set_directive(config_text *text, const char *name, const char *value);

    /** Removes every line of the common part that sets @p name. */
    void config_remove_directive(config_text *text, const char *name);

    /**
     * The line of AUTOEXEC.BAT that runs @p program, given as its name without extension, such as KEYB: whether it
     * is written KEYB, keyb.exe or C:\\DOS64\\KEYB.EXE, after @, LH or LOADHIGH. -1 when none does.
     */
    long config_find_command(const config_text *text, const char *program);

    /** Puts @p line in the place of the line that runs @p program, or adds it at the end. */
    bool config_set_command(config_text *text, const char *program, const char *line);

    /** Removes every line that runs @p program. */
    void config_remove_command(config_text *text, const char *program);

#ifdef __cplusplus
}
#endif

#endif